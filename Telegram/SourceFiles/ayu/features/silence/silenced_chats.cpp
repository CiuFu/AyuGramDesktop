// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/silence/silenced_chats.h"

#include "api/api_updates.h"
#include "apiwrap.h"
#include "ayu/ayu_settings.h"
#include "ayu/data/messages_storage.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_forum.h"
#include "data/data_histories.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/painter.h"
#include "window/notifications_manager.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

namespace Ayu::Silence {
namespace {

constexpr auto kRestoreShortPollDelay = crl::time(1000);

} // namespace

bool CanSilencePeer(PeerData *peer) {
	return peer
		&& (peer->isChat()
			|| (peer->isChannel() && !peer->isMonoforum()));
}

bool CanSilencePeerId(PeerId peerId) {
	return peerIsChat(peerId) || peerIsChannel(peerId);
}

bool IsSilenced(PeerId peerId) {
	return CanSilencePeerId(peerId)
		&& AyuSettings::getInstance().isPeerSilenced(peerId.value);
}

TimeId FrozenTimeId(PeerId peerId) {
	if (!IsSilenced(peerId)) {
		return 0;
	}
	return TimeId(AyuSettings::getInstance().silencedPeerDate(peerId.value));
}

void SetSilenced(
		not_null<History*> history,
		bool silenced,
		Window::SessionController *controller) {
	const auto peer = history->peer;
	if (silenced && !CanSilencePeer(peer)) {
		return;
	}
	if (IsSilenced(peer->id) == silenced) {
		return;
	}

	const auto channel = peer->asChannel();
	if (silenced) {
		const auto currentTime = history->chatListTimeId();
		const auto frozenTime = (currentTime > 0)
			? currentTime
			: base::unixtime::now();
		history->refreshSilencedState([&] {
			AyuSettings::getInstance().addSilencedPeer(
				peer->id.value,
				frozenTime);
		});
		Core::App().notifications().clearIncomingFromHistory(history);
		if (channel) {
			channel->ptsInit(0);
			channel->ptsSetWaitingForShortPoll(-1);
		}
		if (!history->folder()
			&& !history->useTopPromotion()
			&& (!channel || !channel->isCommunity())) {
			history->session().api().toggleHistoryArchived(
				history,
				true,
				[] {});
		}
		if (controller) {
			controller->showToast(tr::ayu_SilenceChatToast(tr::now));
		}
		return;
	}

	history->refreshSilencedState([&] {
		AyuSettings::getInstance().removeSilencedPeer(peer->id.value);
	});
	if (channel) {
		channel->ptsInit(0);
	}

	const auto session = &history->session();
	const auto isOpenInAnyWindow = [&] {
		for (const auto &window : session->windows()) {
			if (window->activeChatCurrent().history() == history) {
				return true;
			}
		}
		return false;
	}();
	if (!isOpenInAnyWindow) {
		history->clear(History::ClearType::Unload);
	}
	if (const auto last = history->lastMessage()
		; last && last->Has<HistoryServiceClearHistory>()) {
		history->owner().destroyMessageWithCacheCleanup(last);
	}

	const auto peerId = peer->id;
	const auto weakSession = base::make_weak(session);
	history->owner().histories().requestDialogEntry(
		history,
		[weakSession, peerId] {
			const auto strong = weakSession.get();
			if (!strong || IsSilenced(peerId)) {
				return;
			}
			const auto h = strong->data().historyLoaded(peerId);
			if (!h) {
				return;
			}
			if (const auto ch = h->peer->asChannel()) {
				if (strong->updates().inActiveChats(ch)) {
					ch->ptsSetWaitingForShortPoll(kRestoreShortPollDelay);
				}
				if (const auto forum = ch->forum()) {
					forum->reloadTopics();
				}
			}
			h->clear(History::ClearType::Unload);
			for (const auto &window : strong->windows()) {
				if (window->activeChatCurrent().history() == h) {
					window->showPeerHistory(
						h->peer,
						Window::SectionShow::Way::ClearStack,
						ShowAtTheEndMsgId);
				}
			}
		});
	if (controller) {
		controller->showToast(tr::ayu_UnsilenceChatToast(tr::now));
	}
}

void SetSilencedById(
		not_null<Main::Session*> session,
		PeerId peerId,
		bool silenced,
		Window::SessionController *controller) {
	if (const auto history = session->data().historyLoaded(peerId)) {
		SetSilenced(history, silenced, controller);
	} else if (!silenced && IsSilenced(peerId)) {
		AyuSettings::getInstance().removeSilencedPeer(peerId.value);
		if (controller) {
			controller->showToast(tr::ayu_UnsilenceChatToast(tr::now));
		}
	}
}

void ClearLocalHistory(
		not_null<History*> history,
		Window::SessionController *controller) {
	const auto peer = history->peer;
	if (!CanSilencePeer(peer)) {
		return;
	}
	AyuMessages::clearDeletedMessages(peer, 0);
	history->destroyDeletedMessages(0);
	history->clear(History::ClearType::ClearHistory);
	if (const auto migrated = history->migrateFrom()) {
		AyuMessages::clearDeletedMessages(migrated->peer, 0);
		migrated->destroyDeletedMessages(0);
		migrated->clear(History::ClearType::ClearHistory);
	}
	if (controller) {
		controller->showToast(tr::ayu_ClearLocalHistoryToast(tr::now));
	}
}

void ShowSilencedChatsBox(not_null<Window::SessionController*> controller) {
	const auto weakController = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::ayu_SilencedChats());
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });

		const auto list = box->addRow(
			object_ptr<Ui::VerticalLayout>(box),
			style::margins());
		const auto rebuild = [=] {
			const auto strong = weakController.get();
			if (!strong) {
				return;
			}
			const auto session = &strong->session();
			list->clear();
			const auto &peers = AyuSettings::getInstance().silencedPeers();
			if (peers.empty()) {
				Ui::AddDividerText(list, tr::ayu_SilencedChatsEmpty());
			} else {
				for (const auto &[rawId, frozenDate] : peers) {
					const auto peerId = PeerId(rawId);
					const auto peer = session->data().peerLoaded(peerId);
					const auto bareId = peerId.value & PeerId::kChatTypeMask;
					const auto title = peer
						? peer->name()
						: u"ID: %1"_q.arg(bareId);
					const auto row = Settings::AddButtonWithLabel(
						list,
						rpl::single(title),
						tr::ayu_UnsilenceChat(),
						st::settingsButtonNoIcon);
					row->setClickedCallback([=] {
						if (const auto ctrl = weakController.get()) {
							SetSilencedById(
								&ctrl->session(),
								peerId,
								false,
								ctrl);
						}
					});
				}
			}
			const auto width = box->width() ? box->width() : st::boxWidth;
			list->resizeToWidth(width);
		};
		rebuild();
		AyuSettings::getInstance().silencedPeersChanges(
		) | rpl::on_next([=] {
			crl::on_main(box, rebuild);
		}, box->lifetime());
	}));
}

SilencedBar::SilencedBar(
	not_null<QWidget*> parent,
	not_null<Window::SessionController*> controller,
	not_null<History*> history)
: _controller(controller)
, _history(history)
, _wrap(parent, object_ptr<Ui::AbstractButton>(parent))
, _shadow(std::make_unique<Ui::PlainShadow>(parent)) {
	_wrap.hide(anim::type::instant);
	_shadow->hide();

	_shadow->showOn(rpl::combine(
		_wrap.shownValue(),
		_wrap.heightValue(),
		rpl::mappers::_1 && rpl::mappers::_2 > 0
	) | rpl::filter([=](bool shown) {
		return (shown == _shadow->isHidden());
	}));

	setup(history);
}

SilencedBar::~SilencedBar() = default;

void SilencedBar::setShadowGeometryPostprocess(
		Fn<QRect(QRect)> postprocess) {
	_shadowGeometryPostprocess = std::move(postprocess);
	updateShadowGeometry(_wrap.geometry());
}

void SilencedBar::updateShadowGeometry(QRect wrapGeometry) {
	const auto regular = QRect(
		wrapGeometry.x(),
		wrapGeometry.y() + wrapGeometry.height(),
		wrapGeometry.width(),
		st::lineWidth);
	_shadow->setGeometry(_shadowGeometryPostprocess
		? _shadowGeometryPostprocess(regular)
		: regular);
}

void SilencedBar::setup(not_null<History*> history) {
	_wrap.geometryValue(
	) | rpl::on_next([=](QRect rect) {
		updateShadowGeometry(rect);
	}, _wrap.lifetime());

	const auto button = static_cast<Ui::AbstractButton*>(_wrap.entity());
	button->resize(0, st::historyTranslateBarHeight);
	button->setAttribute(Qt::WA_OpaquePaintEvent);

	button->paintRequest(
	) | rpl::on_next([=](QRect clip) {
		QPainter(button).fillRect(clip, st::historyComposeButtonBg);
	}, button->lifetime());

	button->setClickedCallback([=] {
		SetSilenced(_history, false, _controller);
	});

	const auto label = Ui::CreateChild<Ui::FlatLabel>(
		button,
		st::historyTranslateLabel);
	label->setAttribute(Qt::WA_TransparentForMouseEvents);

	const auto updateLabelGeometry = [=] {
		const auto skip = st::semiboldFont->spacew * 2;
		const auto available = std::max(0, _wrap.width() - 2 * skip);
		const auto natural = label->textMaxWidth();
		label->resizeToWidth(std::min(natural, available));
		label->move(
			(_wrap.width() - label->width()) / 2,
			(_wrap.height() - label->height()) / 2);
	};

	_wrap.sizeValue(
	) | rpl::on_next([=] {
		updateLabelGeometry();
	}, lifetime());
	tr::ayu_SilencedBarText(
	) | rpl::on_next([=](const QString &text) {
		label->setText(text);
		updateLabelGeometry();
	}, lifetime());

	const auto updateShown = [=](anim::type animated) {
		_wrap.toggle(IsSilenced(history->peer->id), animated);
	};
	updateShown(anim::type::instant);
	AyuSettings::getInstance().silencedPeersChanges(
	) | rpl::on_next([=] {
		updateShown(anim::type::normal);
	}, lifetime());
}

void SilencedBar::raise() {
	_wrap.raise();
	_shadow->raise();
}

void SilencedBar::finishAnimating() {
	_wrap.finishAnimating();
}

void SilencedBar::move(int x, int y) {
	_wrap.move(x, y);
}

void SilencedBar::resizeToWidth(int width) {
	_wrap.entity()->resizeToWidth(width);
}

int SilencedBar::height() const {
	return _wrap.height();
}

rpl::producer<int> SilencedBar::heightValue() const {
	return _wrap.heightValue();
}

} // namespace Ayu::Silence
