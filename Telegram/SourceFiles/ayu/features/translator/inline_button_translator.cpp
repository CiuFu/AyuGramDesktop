// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/translator/inline_button_translator.h"

#include "base/algorithm.h"
#include "base/flat_set.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_reply_markup.h"
#include "ui/text/format_values.h"
#include "ui/text/text_entity.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>
#include <list>
#include <unordered_map>

namespace Ayu::Translator {
namespace {

constexpr auto kMaxInlineButtonCacheSize = size_t(1500);

[[nodiscard]] const QRegularExpression &CreditsCurrencyRegExp() {
	static const auto RegExp = QRegularExpression(
		u"\\b"_q + Ui::kCreditsCurrency + u"\\b"_q);
	return RegExp;
}

[[nodiscard]] bool HasUnicodeLetters(const QString &text) {
	const auto size = text.size();
	for (auto i = 0; i < size; ++i) {
		const auto ch = text.at(i);
		if (ch.isHighSurrogate() && (i + 1 < size)) {
			const auto low = text.at(i + 1);
			if (low.isLowSurrogate()) {
				++i;
				if (QChar::isLetter(QChar::surrogateToUcs4(ch, low))) {
					return true;
				}
				continue;
			}
		}
		if (ch.isLetter()) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool IsPureHandleOrUrl(const QString &trimmed) {
	for (const auto ch : trimmed) {
		if (ch.isSpace()) {
			return false;
		}
	}
	return trimmed.startsWith(u"@"_q)
		|| trimmed.startsWith(u"http://"_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"https://"_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"t.me/"_q, Qt::CaseInsensitive);
}

[[nodiscard]] QString MakeCacheKey(
		TranslationProvider provider,
		LanguageId to,
		const QString &text) {
	const auto code = to.twoLetterCode();
	if (code.isEmpty() || text.isEmpty()) {
		return QString();
	}
	return QString::number(int(provider))
		+ QChar(0x1F)
		+ code
		+ QChar(0x1F)
		+ text;
}

class InlineButtonCache final {
public:
	[[nodiscard]] std::optional<QString> lookup(const QString &key);
	void store(const QString &key, const QString &value);
	void clear();

private:
	using List = std::list<std::pair<QString, QString>>;

	List _list;
	std::unordered_map<QString, List::iterator> _map;

};

std::optional<QString> InlineButtonCache::lookup(const QString &key) {
	if (key.isEmpty()) {
		return std::nullopt;
	}
	const auto it = _map.find(key);
	if (it == _map.end()) {
		return std::nullopt;
	}
	_list.splice(_list.begin(), _list, it->second);
	return _list.front().second;
}

void InlineButtonCache::store(const QString &key, const QString &value) {
	if (key.isEmpty() || value.isEmpty()) {
		return;
	}
	const auto it = _map.find(key);
	if (it != _map.end()) {
		_list.erase(it->second);
		_map.erase(it);
	}
	_list.emplace_front(key, value);
	_map[key] = _list.begin();
	if (_list.size() > kMaxInlineButtonCacheSize) {
		_map.erase(_list.back().first);
		_list.pop_back();
	}
}

void InlineButtonCache::clear() {
	_list.clear();
	_map.clear();
}

InlineButtonCache &ButtonCache() {
	static auto Instance = InlineButtonCache();
	return Instance;
}

} // namespace

QString PrepareInlineButtonTextForTranslation(
		const HistoryMessageMarkupButton &button) {
	if (button.type == HistoryMessageMarkupButton::Type::Buy) {
		return base::duplicate(button.text).replace(
			CreditsCurrencyRegExp(),
			QChar(0x2B50));
	}
	return button.text;
}

bool IsTranslatableInlineButton(const HistoryMessageMarkupButton &button) {
	using Type = HistoryMessageMarkupButton::Type;
	if (button.type == Type::SuggestDecline
		|| button.type == Type::SuggestAccept
		|| button.type == Type::SuggestChange) {
		return false;
	}
	const auto prepared = PrepareInlineButtonTextForTranslation(button);
	const auto trimmed = prepared.trimmed();
	if (trimmed.isEmpty() || IsPureHandleOrUrl(trimmed)) {
		return false;
	}
	return HasUnicodeLetters(trimmed);
}

bool HasTranslatableInlineButtons(not_null<const HistoryItem*> item) {
	const auto markup = item->inlineReplyMarkup();
	if (!markup
		|| markup->data.rows.empty()
		|| markup->hiddenBy(item->media())) {
		return false;
	}
	for (const auto &row : markup->data.rows) {
		for (const auto &button : row) {
			if (IsTranslatableInlineButton(button)) {
				return true;
			}
		}
	}
	return false;
}

QString CollectInlineButtonsTextForRecognition(
		not_null<const HistoryItem*> item) {
	const auto markup = item->inlineReplyMarkup();
	if (!markup
		|| markup->data.rows.empty()
		|| markup->hiddenBy(item->media())) {
		return QString();
	}
	auto seen = base::flat_set<QString>();
	auto parts = QStringList();
	for (const auto &row : markup->data.rows) {
		for (const auto &button : row) {
			if (!IsTranslatableInlineButton(button)) {
				continue;
			}
			const auto prepared = PrepareInlineButtonTextForTranslation(
				button);
			if (seen.emplace(prepared).second) {
				parts.push_back(prepared);
			}
		}
	}
	return parts.join(QChar('\n'));
}

QString NormalizeTranslatedInlineButtonText(
		const HistoryMessageMarkupButton &button,
		const QString &translated) {
	const auto cleaned = TextUtilities::SingleLine(translated).trimmed();
	if (cleaned.isEmpty()) {
		return QString();
	}
	if (button.type == HistoryMessageMarkupButton::Type::Buy) {
		const auto prepared = PrepareInlineButtonTextForTranslation(button);
		if (prepared.contains(QChar(0x2B50))
			&& !cleaned.contains(QChar(0x2B50))
			&& !CreditsCurrencyRegExp().match(cleaned).hasMatch()) {
			return QString();
		}
	}
	return cleaned;
}

std::optional<QString> LookupInlineButtonCache(
		TranslationProvider provider,
		LanguageId to,
		const QString &text) {
	return ButtonCache().lookup(MakeCacheKey(provider, to, text));
}

void StoreInlineButtonCache(
		TranslationProvider provider,
		LanguageId to,
		const QString &text,
		const QString &translated) {
	ButtonCache().store(MakeCacheKey(provider, to, text), translated);
}

void ResetInlineButtonCache() {
	ButtonCache().clear();
}

} // namespace Ayu::Translator
