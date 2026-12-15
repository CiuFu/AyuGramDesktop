/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/history_view_translate_tracker.h"

#include "api/api_transcribes.h"
#include "apiwrap.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_flags.h"
#include "data/data_peer.h"
#include "data/data_peer_values.h" // Data::AmPremiumValue.
#include "data/data_session.h"
#include "history/view/history_view_element.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "iv/iv_rich_page.h"
#include "lang/translate_provider.h"
#include "main/main_session.h"
#include "spellcheck/platform/platform_language.h"

// AyuGram includes
#include "ayu/ayu_settings.h"
#include "ayu/features/translator/inline_button_translator.h"


namespace HistoryView {
namespace {

constexpr auto kEnoughForRecognition = 10;
constexpr auto kEnoughForTranslation = 6;
constexpr auto kMaxCheckInBunch = 100;
constexpr auto kRequestLengthLimit = 24 * 1024;
constexpr auto kRequestCountLimit = 20;

} // namespace

struct TranslateTracker::ButtonBatchState {
	struct PendingItem {
		FullMsgId id;
		uint32 version = 0;
		base::flat_map<QString, QString> results;
		base::flat_set<QString> neededKeys;
	};

	LanguageId to;
	TranslationProvider provider = TranslationProvider::Telegram;
	uint64 token = 0;
	std::vector<PendingItem> items;
	std::vector<QString> uniqueTexts;
	base::flat_map<QString, QString> translated;
};

TranslateTracker::TranslateTracker(not_null<History*> history)
: _history(history)
, _provider(Ui::CreateTranslateProvider(&_history->session()))
, _api(&_history->session().mtp())
, _limit(kEnoughForRecognition) {
	setup();
}

TranslateTracker::~TranslateTracker() {
	cancelToRequest();
	cancelSentRequest();
	cancelButtonsToRequest();
	cancelSentButtonRequest();
}

void TranslateTracker::setup() {
	const auto peer = _history->peer;
	peer->updateFull();

	const auto channel = peer->asChannel();
	auto autoTranslationValue = (channel
		? (channel->flagsValue() | rpl::type_erased)
		: rpl::single(Data::Flags<ChannelDataFlags>::Change({}, {}))
		) | rpl::map([=](Data::Flags<ChannelDataFlags>::Change data) {
		return (data.value & ChannelDataFlag::AutoTranslation);
	}) | rpl::distinct_until_changed();

	using namespace rpl::mappers;
	_trackingLanguage = Core::App().settings().translateChatEnabledValue();
	_trackingLanguage.value() | rpl::on_next([=](bool tracking) {
		_trackingLifetime.destroy();
		if (tracking) {
			recognizeCollected();
			trackSkipLanguages();
			trackTranslationDisabled();
		} else {
			checkRecognized({});
			stopAndRevert();
		}
	}, _lifetime);

	AyuSettings::getInstance().translationProviderChanges(
	) | rpl::on_next([=](TranslationProvider) {
		resetProvider();
	}, _lifetime);

	AyuSettings::getInstance().translateInlineButtonsChanges(
	) | rpl::on_next([=](bool enabled) {
		refreshInlineButtons(enabled);
	}, _lifetime);

	_history->session().changes().messageUpdates(
		Data::MessageUpdate::Flag::ReplyMarkup
	) | rpl::on_next([=](const Data::MessageUpdate &update) {
		const auto item = update.item;
		if ((item->history() != _history)
			&& (item->history() != _history->migrateFrom())) {
			return;
		}
		if (!item->effectiveTranslationTo()
			|| !AyuSettings::getInstance().translateInlineButtons()) {
			return;
		}
		const auto id = item->fullId();
		if (!item->Has<HistoryMessageTranslation>()
			&& !_itemsForRecognize.contains(id)) {
			return;
		}
		crl::on_main(this, [=] {
			handleReplyMarkupUpdated(id);
		});
	}, _lifetime);
}

bool TranslateTracker::enoughForRecognition() const {
	return _itemsForRecognize.size() >= kEnoughForRecognition;
}

void TranslateTracker::startBunch() {
	_addedInBunch = 0;
	_bunchTranslatedTo = _history->translatedTo();
	++_generation;
}

bool TranslateTracker::add(not_null<Element*> view) {
	const auto item = view->data();
	const auto only = view->isOnlyEmojiAndSpaces();
	if (only != OnlyEmojiAndSpaces::Unknown) {
		item->cacheOnlyEmojiAndSpaces(only == OnlyEmojiAndSpaces::Yes);
	}
	return add(item, false);
}

bool TranslateTracker::add(not_null<HistoryItem*> item) {
	return add(item, false);
}

bool TranslateTracker::add(
		not_null<HistoryItem*> item,
		bool skipDependencies) {
	Expects(_addedInBunch >= 0);

	const auto manual = bool(item->manualTranslationTo());
	if ((item->out()
			&& !item->history()->peer->autoTranslation()
			&& !manual)
		|| item->isService()
		|| !item->isRegular()) {
		return false;
	}
	if (_bunchTranslatedTo && item->manualTranslationTo()) {
		item->setManualTranslation(false, {});
	}
	if (const auto markup = item->inlineReplyMarkup()) {
		if (markup->inlineKeyboard
			&& (markup->inlineKeyboard->usesTranslatedText()
				!= item->usesTranslatedInlineButtons())) {
			markup->inlineKeyboard = nullptr;
			_history->owner().requestItemResize(item);
		}
	}
	const auto onlyEmojiAndSpaces = item->isOnlyEmojiAndSpaces();
	const auto hasButtons
		= AyuSettings::getInstance().translateInlineButtons()
		&& Ayu::Translator::HasTranslatableInlineButtons(item);
	if (onlyEmojiAndSpaces && !hasButtons) {
		return false;
	}
	const auto targetTo = _bunchTranslatedTo
		? _bunchTranslatedTo
		: item->manualTranslationTo();
	if (item->translationShowRequiresCheck(targetTo)) {
		_switchTranslations[item] = targetTo;
	}
	if (!skipDependencies) {
		if (const auto reply = item->Get<HistoryMessageReply>()) {
			if (const auto to = reply->resolvedMessage.get()) {
				add(to, true);
			}
		}
#if 0 // I hope this is not needed, although I'm not sure.
		if (item->groupId()) {
			if (const auto group = _history->owner().groups().find(item)) {
				for (const auto &other : group->items) {
					if (other != item) {
						add(other, true);
					}
				}
			}
		}
#endif
	}
	const auto id = item->fullId();
	const auto i = _itemsForRecognize.find(id);
	if (i != end(_itemsForRecognize)) {
		i->second.generation = _generation;
		return true;
	}
	const auto text = onlyEmojiAndSpaces
		? Ayu::Translator::CollectInlineButtonsTextForRecognition(item)
		: item->originalText().text;
	_itemsForRecognize.emplace(id, ItemForRecognize{
		.generation = _generation,
		.id = (_trackingLanguage.current()
			? Platform::Language::Recognize(text)
			: MaybeLanguageId{ text }),
	});
	++_addedInBunch;
	return true;
}

void TranslateTracker::switchTranslation(
		not_null<HistoryItem*> item,
		LanguageId id) {
	_history->session().api().transcribes().checkSummaryToTranslate(
		item->fullId());
	if (!id) {
		item->translationShowRequiresRequest({});
		return;
	}
	const auto needsText = !item->isOnlyEmojiAndSpaces();
	if (needsText && item->translationShowRequiresRequest(id)) {
		_itemsToRequest.insert_or_assign(item->fullId(), ItemToRequest{
			.to = id,
			.length = int(item->originalText().text.size()),
			.rich = (_provider->supportsMessageId()
				&& (item->richPage() != nullptr)),
		});
	} else if (!needsText) {
		item->translationEnsureUsed(id);
	}
	if (item->startInlineButtonsTranslationRequest(id)) {
		_buttonItemsToRequest.insert_or_assign(item->fullId(), id);
	}
}

void TranslateTracker::finishBunch() {
	if (_addedInBunch > 0) {
		accumulate_max(_limit, _addedInBunch + kEnoughForRecognition);
		_addedInBunch = -1;
		applyLimit();
		if (_trackingLanguage.current()) {
			checkRecognized();
		}
	}
	if (!_switchTranslations.empty()) {
		auto switching = base::take(_switchTranslations);
		for (const auto &[item, id] : switching) {
			switchTranslation(item, id);
		}
		_switchTranslations = std::move(switching);
		_switchTranslations.clear();
	}
	requestSome();
	requestSomeButtons();
}

void TranslateTracker::addBunchFromBlocks() {
	if (enoughForRecognition()) {
		return;
	}
	startBunch();
	const auto guard = gsl::finally([&] {
		finishBunch();
	});

	auto check = kMaxCheckInBunch;
	for (const auto &block : _history->blocks) {
		for (const auto &view : block->messages) {
			if (!check-- || (add(view.get()) && enoughForRecognition())) {
				return;
			}
		}
	}
}

void TranslateTracker::addBunchFrom(
		const std::vector<not_null<Element*>> &views) {
	if (enoughForRecognition()) {
		return;
	}
	startBunch();
	const auto guard = gsl::finally([&] {
		finishBunch();
	});

	auto check = kMaxCheckInBunch;
	for (const auto &view : views) {
		if (!check-- || (add(view.get()) && enoughForRecognition())) {
			return;
		}
	}
}

void TranslateTracker::toggleManualTranslation(not_null<HistoryItem*> item) {
	if (_history->translatedTo()
		|| item->isService()
		|| !item->isRegular()) {
		return;
	}
	const auto id = item->fullId();
	if (item->isManualTranslationActive()) {
		_itemsToRequest.remove(id);
		_buttonItemsToRequest.remove(id);
		item->setManualTranslation(false, {});
		return;
	}
	const auto to = Core::App().settings().translateTo();
	if (!to) {
		return;
	}
	item->setManualTranslation(true, to);
	switchTranslation(item, to);
	requestSome();
	requestSomeButtons();
}

void TranslateTracker::cancelToRequest() {
	if (!_itemsToRequest.empty()) {
		const auto owner = &_history->owner();
		for (const auto &[id, entry] : base::take(_itemsToRequest)) {
			if (const auto item = owner->message(id)) {
				item->translationShowRequiresRequest({});
			}
		}
	}
}

void TranslateTracker::cancelSentRequest() {
	if (_requestInProcess) {
		const auto owner = &_history->owner();
		for (const auto &id : base::take(_requested)) {
			if (const auto item = owner->message(id)) {
				item->translationShowRequiresRequest({});
			}
		}
		++_requestToken;
		_requestInProcess = false;
	}
}

void TranslateTracker::cancelButtonsToRequest() {
	if (!_buttonItemsToRequest.empty()) {
		const auto owner = &_history->owner();
		for (const auto &[id, to] : base::take(_buttonItemsToRequest)) {
			if (const auto item = owner->message(id)) {
				item->cancelInlineButtonsTranslationRequest();
			}
		}
	}
}

void TranslateTracker::cancelSentButtonRequest() {
	if (_buttonRequestInProcess) {
		const auto owner = &_history->owner();
		for (const auto &id : base::take(_buttonRequested)) {
			if (const auto item = owner->message(id)) {
				item->cancelInlineButtonsTranslationRequest();
			}
		}
		++_buttonRequestToken;
		_buttonRequestInProcess = false;
	}
}

void TranslateTracker::stopAndRevert() {
	cancelToRequest();
	cancelSentRequest();
	cancelButtonsToRequest();
	cancelSentButtonRequest();
	const auto owner = &_history->owner();
	for (const auto &[id, entry] : _itemsForRecognize) {
		if (const auto item = owner->message(id)) {
			if (item->translation()
				&& item->translationShowRequiresCheck({})) {
				item->translationShowRequiresRequest({});
			}
		}
	}
	_history->translateTo({});
	if (const auto migrated = _history->migrateFrom()) {
		migrated->translateTo({});
	}
}

void TranslateTracker::resetProvider() {
	cancelToRequest();
	cancelSentRequest();
	cancelButtonsToRequest();
	cancelSentButtonRequest();
	_provider = Ui::CreateTranslateProvider(&_history->session());
	invalidateTranslations();
}

void TranslateTracker::refreshInlineButtons(bool enabled) {
	if (!enabled) {
		cancelButtonsToRequest();
		cancelSentButtonRequest();
	}
	const auto refresh = [&](not_null<History*> history) {
		for (const auto &block : history->blocks) {
			for (const auto &view : block->messages) {
				const auto item = view->data();
				if (const auto markup = item->inlineReplyMarkup()) {
					if (markup->inlineKeyboard
						|| item->Has<HistoryMessageTranslation>()) {
						markup->inlineKeyboard = nullptr;
						history->owner().requestItemResize(item);
					}
				}
			}
		}
	};
	refresh(_history);
	if (const auto migrated = _history->migrateFrom()) {
		refresh(migrated);
	}
}

void TranslateTracker::handleReplyMarkupUpdated(FullMsgId itemId) {
	if (!AyuSettings::getInstance().translateInlineButtons()) {
		return;
	}
	const auto item = _history->owner().message(itemId);
	if (!item) {
		return;
	}
	const auto to = item->effectiveTranslationTo();
	if (!to) {
		return;
	}
	const auto manual = bool(item->manualTranslationTo());
	if ((item->out()
			&& !item->history()->peer->autoTranslation()
			&& !manual)
		|| item->isService()
		|| !item->isRegular()
		|| !item->translationShowRequiresCheck(to)) {
		return;
	}
	switchTranslation(item, to);
	requestSome();
	requestSomeButtons();
}

void TranslateTracker::invalidateTranslations() {
	const auto clear = [&](not_null<History*> history) {
		for (const auto &block : history->blocks) {
			for (const auto &view : block->messages) {
				const auto item = view->data();
				if (!item->Has<HistoryMessageTranslation>()) {
					continue;
				}
				item->removeTranslationBit();
				history->owner().requestItemTextRefresh(item);
			}
		}
	};
	clear(_history);
	if (const auto migrated = _history->migrateFrom()) {
		clear(migrated);
	}
}

void TranslateTracker::requestSome() {
	if (_requestInProcess || _itemsToRequest.empty()) {
		return;
	}
	const auto to = _itemsToRequest.back().second.to;
	if (!to) {
		cancelToRequest();
		return;
	}
	_requested.clear();
	_requested.reserve(_itemsToRequest.size());
	const auto session = &_history->session();
	const auto peerId = _itemsToRequest.back().first.peer;
	const auto rich = _itemsToRequest.back().second.rich;
	auto length = 0;
	for (auto i = _itemsToRequest.end(); i != _itemsToRequest.begin();) {
		--i;
		if (i->first.peer != peerId
			|| i->second.rich != rich
			|| i->second.to != to) {
			break;
		}
		length += i->second.length;
		_requested.push_back(i->first);
		i = _itemsToRequest.erase(i);
		if (_requested.size() >= kRequestCountLimit
			|| length >= kRequestLengthLimit) {
			break;
		}
	}
	if (_requested.empty()) {
		return;
	}
	if (rich) {
		requestSomeRich(to, peerId);
		return;
	}
	const auto owner = &session->data();
	auto requests = std::vector<Ui::TranslateProviderRequest>();
	requests.reserve(_requested.size());
	auto ids = std::vector<FullMsgId>();
	ids.reserve(_requested.size());
	for (const auto &id : _requested) {
		if (const auto item = owner->message(id)) {
			if (item->effectiveTranslationTo() == to) {
				requests.push_back(Ui::PrepareTranslateProviderRequest(
					_provider.get(),
					session->data().peer(id.peer),
					id.msg,
					item->originalText()));
				ids.push_back(id);
			}
		}
	}
	_requested = std::move(ids);
	if (_requested.empty()) {
		requestSome();
		return;
	}
	_requestInProcess = true;
	const auto requestToken = ++_requestToken;
	_provider->requestBatch(
		std::move(requests),
		to,
		[=](int index, Ui::TranslateProviderResult result) {
			if (!_requestInProcess || (_requestToken != requestToken)) {
				return;
			}
			if (index < 0 || index >= _requested.size()) {
				return;
			}
			const auto &id = _requested[index];
			if (const auto item = owner->message(id)) {
				item->translationDone(
					to,
					result.text.value_or(TextWithEntities()));
			}
		},
		[=] {
			if (!_requestInProcess || (_requestToken != requestToken)) {
				return;
			}
			_requestInProcess = false;
			_requested.clear();
			requestSome();
		});
}

void TranslateTracker::requestSomeRich(LanguageId to, PeerId peerId) {
	const auto session = &_history->session();
	const auto owner = &session->data();
	const auto peer = owner->peerLoaded(peerId);
	if (!peer) {
		for (const auto &id : base::take(_requested)) {
			if (const auto item = owner->message(id)) {
				item->translationDone(to, TextWithEntities());
			}
		}
		requestSome();
		return;
	}
	auto mtpIds = QVector<MTPint>();
	mtpIds.reserve(_requested.size());
	auto ids = std::vector<FullMsgId>();
	ids.reserve(_requested.size());
	for (const auto &id : _requested) {
		const auto item = owner->message(id);
		if (item
			&& item->richPage()
			&& (item->effectiveTranslationTo() == to)) {
			mtpIds.push_back(MTP_int(id.msg));
			ids.push_back(id);
		}
	}
	_requested = std::move(ids);
	if (_requested.empty()) {
		requestSome();
		return;
	}
	_requestInProcess = true;
	const auto requestToken = ++_requestToken;
	const auto finish = [=] {
		_requestInProcess = false;
		_requested.clear();
		requestSome();
	};
	using Flag = MTPmessages_TranslateRichMessage::Flag;
	_api.request(MTPmessages_TranslateRichMessage(
		MTP_flags(Flag::f_peer | Flag::f_id),
		peer->input(),
		MTP_vector<MTPint>(mtpIds),
		MTPVector<MTPInputRichMessage>(),
		MTP_string(to.twoLetterCode()),
		MTPstring()
	)).done([=](const MTPmessages_TranslatedRichMessage &result) {
		if (!_requestInProcess || (_requestToken != requestToken)) {
			return;
		}
		const auto &list = result.data().vresult().v;
		for (auto i = 0, count = int(_requested.size()); i != count; ++i) {
			if (const auto item = owner->message(_requested[i])) {
				item->translationDone(to, (i < list.size())
					? Iv::ParseRichPage(session, list[i])
					: nullptr);
			}
		}
		finish();
	}).fail([=](const MTP::Error &) {
		if (!_requestInProcess || (_requestToken != requestToken)) {
			return;
		}
		for (const auto &id : _requested) {
			if (const auto item = owner->message(id)) {
				item->translationDone(to, TextWithEntities());
			}
		}
		finish();
	}).send();
}

void TranslateTracker::requestSomeButtons() {
	if (_buttonRequestInProcess || _buttonItemsToRequest.empty()) {
		return;
	}
	const auto to = _buttonItemsToRequest.back().second;
	if (!to || !AyuSettings::getInstance().translateInlineButtons()) {
		cancelButtonsToRequest();
		return;
	}
	_buttonRequested.clear();
	using namespace Ayu::Translator;
	const auto provider = AyuSettings::getInstance().translationProvider();
	const auto owner = &_history->owner();
	auto state = std::make_shared<ButtonBatchState>();
	state->to = to;
	state->provider = provider;
	auto uniqueIndex = base::flat_map<QString, int>();
	auto length = 0;

	while (!_buttonItemsToRequest.empty()) {
		auto it = _buttonItemsToRequest.end();
		--it;
		if (it->second != to) {
			break;
		}
		const auto id = it->first;
		_buttonItemsToRequest.erase(it);

		const auto item = owner->message(id);
		if (!item) {
			continue;
		}
		const auto existing = item->translation();
		if (!existing
			|| (existing->to != to)
			|| (item->effectiveTranslationTo() != to)) {
			continue;
		}
		const auto version = existing->inlineButtonsVersion;
		const auto markup = item->inlineReplyMarkup();
		if (!markup
			|| markup->data.rows.empty()
			|| markup->hiddenBy(item->media())) {
			item->inlineButtonsTranslationDone(to, version, {});
			continue;
		}
		auto pending = ButtonBatchState::PendingItem{
			.id = id,
			.version = version,
		};
		for (const auto &row : markup->data.rows) {
			for (const auto &button : row) {
				if (!IsTranslatableInlineButton(button)) {
					continue;
				}
				const auto key = PrepareInlineButtonTextForTranslation(
					button);
				if (existing->inlineButtons.contains(key)) {
					continue;
				}
				if (const auto cached = LookupInlineButtonCache(
						provider,
						to,
						key)) {
					const auto normalized
						= NormalizeTranslatedInlineButtonText(
							button,
							*cached);
					if (!normalized.isEmpty()) {
						pending.results.insert_or_assign(key, normalized);
					}
					continue;
				}
				if (pending.neededKeys.emplace(key).second) {
					if (uniqueIndex.emplace(
							key,
							int(state->uniqueTexts.size())).second) {
						state->uniqueTexts.push_back(key);
						length += int(key.size());
					}
				}
			}
		}
		if (pending.neededKeys.empty()) {
			item->inlineButtonsTranslationDone(
				to,
				pending.version,
				std::move(pending.results));
			continue;
		}
		_buttonRequested.push_back(id);
		state->items.push_back(std::move(pending));
		if (state->items.size() >= kRequestCountLimit
			|| state->uniqueTexts.size() >= kRequestCountLimit
			|| length >= kRequestLengthLimit) {
			break;
		}
	}

	if (state->uniqueTexts.empty()) {
		_buttonRequested.clear();
		if (!_buttonItemsToRequest.empty()) {
			requestSomeButtons();
		}
		return;
	}
	_buttonRequestInProcess = true;
	state->token = ++_buttonRequestToken;
	sendButtonBatchChunk(std::move(state), 0);
}

void TranslateTracker::sendButtonBatchChunk(
		std::shared_ptr<ButtonBatchState> state,
		int offset) {
	const auto total = int(state->uniqueTexts.size());
	if (offset >= total) {
		finishButtonBatch(*state);
		return;
	}
	const auto count = std::min(kRequestCountLimit, total - offset);
	auto requests = std::vector<Ui::TranslateProviderRequest>();
	requests.reserve(count);
	for (auto i = 0; i != count; ++i) {
		requests.push_back(Ui::TranslateProviderRequest{
			.text = TextWithEntities{ state->uniqueTexts[offset + i] },
		});
	}
	const auto token = state->token;
	const auto weak = base::make_weak(this);
	_provider->requestBatch(
		std::move(requests),
		state->to,
		[=](int index, Ui::TranslateProviderResult result) {
			if (!weak
				|| !_buttonRequestInProcess
				|| (_buttonRequestToken != token)) {
				return;
			}
			if (index < 0 || index >= count || !result.text) {
				return;
			}
			const auto &key = state->uniqueTexts[offset + index];
			const auto translated = result.text->text.trimmed();
			if (!translated.isEmpty()) {
				state->translated.insert_or_assign(key, translated);
				Ayu::Translator::StoreInlineButtonCache(
					state->provider,
					state->to,
					key,
					translated);
			}
		},
		[=] {
			if (!weak
				|| !_buttonRequestInProcess
				|| (_buttonRequestToken != token)) {
				return;
			}
			sendButtonBatchChunk(state, offset + count);
		});
}

void TranslateTracker::finishButtonBatch(const ButtonBatchState &state) {
	using namespace Ayu::Translator;
	_buttonRequestInProcess = false;
	_buttonRequested.clear();
	const auto owner = &_history->owner();
	for (const auto &pending : state.items) {
		const auto item = owner->message(pending.id);
		if (!item) {
			continue;
		}
		auto results = pending.results;
		if (const auto markup = item->inlineReplyMarkup()) {
			for (const auto &row : markup->data.rows) {
				for (const auto &button : row) {
					if (!IsTranslatableInlineButton(button)) {
						continue;
					}
					const auto key = PrepareInlineButtonTextForTranslation(
						button);
					const auto it = state.translated.find(key);
					if (it == end(state.translated)) {
						continue;
					}
					const auto normalized
						= NormalizeTranslatedInlineButtonText(
							button,
							it->second);
					if (!normalized.isEmpty()) {
						results.insert_or_assign(key, normalized);
					}
				}
			}
		}
		item->inlineButtonsTranslationDone(
			state.to,
			pending.version,
			std::move(results));
	}
	requestSomeButtons();
}

void TranslateTracker::applyLimit() {
	const auto generationProjection = [](const auto &pair) {
		return pair.second.generation;
	};
	const auto owner = &_history->owner();

	// Erase starting with oldest generation till items count is not too big.
	while (_itemsForRecognize.size() > _limit) {
		const auto oldest = ranges::min_element(
			_itemsForRecognize,
			ranges::less(),
			generationProjection
		)->second.generation;
		for (auto i = begin(_itemsForRecognize)
			; i != end(_itemsForRecognize);) {
			if (i->second.generation == oldest) {
				if (const auto j = _itemsToRequest.find(i->first)
					; j != end(_itemsToRequest)) {
					if (const auto item = owner->message(i->first)) {
						item->translationShowRequiresRequest({});
					}
					_itemsToRequest.erase(j);
				}
				if (const auto k = _buttonItemsToRequest.find(i->first)
					; k != end(_buttonItemsToRequest)) {
					if (const auto item = owner->message(i->first)) {
						item->cancelInlineButtonsTranslationRequest();
					}
					_buttonItemsToRequest.erase(k);
				}
				i = _itemsForRecognize.erase(i);
			} else {
				++i;
			}
		}
	}
}

void TranslateTracker::recognizeCollected() {
	for (auto &[id, entry] : _itemsForRecognize) {
		if (const auto text = std::get_if<QString>(&entry.id)) {
			entry.id = Platform::Language::Recognize(*text);
		}
	}
}

void TranslateTracker::trackSkipLanguages() {
	Core::App().settings().skipTranslationLanguagesValue(
	) | rpl::on_next([=](const std::vector<LanguageId> &skip) {
		const auto wasOfferedFrom = _history->translateOfferedFrom();
		const auto wasTranslatedTo = _history->translatedTo();
		checkRecognized(skip);
		if (wasTranslatedTo
			&& wasOfferedFrom
			&& !_history->translateOfferedFrom()) {
			stopAndRevert();
		}
	}, _trackingLifetime);
}

void TranslateTracker::trackTranslationDisabled() {
	using PeerFlag = Data::PeerUpdate::Flag;
	_history->session().changes().peerFlagsValue(
		_history->peer,
		PeerFlag::TranslationDisabled
	) | rpl::skip(1) | rpl::on_next([=] {
		using TranslationFlag = PeerData::TranslationFlag;
		if (_history->peer->translationFlag() == TranslationFlag::Disabled
			&& _history->translatedTo()) {
			stopAndRevert();
		}
	}, _trackingLifetime);
}

void TranslateTracker::checkRecognized() {
	checkRecognized(Core::App().settings().skipTranslationLanguages());
}

void TranslateTracker::checkRecognized(const std::vector<LanguageId> &skip) {
	if (!_trackingLanguage.current()) {
		_history->translateOfferFrom({});
		return;
	}
	auto languages = base::flat_map<LanguageId, int>();
	for (const auto &[id, entry] : _itemsForRecognize) {
		if (const auto id = std::get_if<LanguageId>(&entry.id)) {
			if (*id && !ranges::contains(skip, *id)) {
				++languages[*id];
			}
		}
	}
	using namespace base;
	const auto count = int(_itemsForRecognize.size());
	constexpr auto p = &flat_multi_map_pair_type<LanguageId, int>::second;
	const auto threshold = (count > kEnoughForRecognition)
		? (count * kEnoughForTranslation / kEnoughForRecognition)
		: _allLoaded
		? std::min(count, kEnoughForTranslation)
		: kEnoughForTranslation;
	const auto translatable = ranges::accumulate(
		languages,
		0,
		ranges::plus(),
		p);
	if (count < kEnoughForTranslation) {
		// Don't change offer by small amount of messages.
	} else if (translatable >= threshold) {
		_history->translateOfferFrom(
			ranges::max_element(languages, ranges::less(), p)->first);
	} else {
		_history->translateOfferFrom({});
	}
}

} // namespace HistoryView
