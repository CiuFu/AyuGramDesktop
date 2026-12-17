// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "data/data_peer_id.h"
#include "ui/wrap/slide_wrap.h"

class History;
class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PlainShadow;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Ayu::Silence {

[[nodiscard]] bool CanSilencePeer(PeerData *peer);
[[nodiscard]] bool CanSilencePeerId(PeerId peerId);
[[nodiscard]] bool IsSilenced(PeerId peerId);
[[nodiscard]] TimeId FrozenTimeId(PeerId peerId);

void SetSilenced(
	not_null<History*> history,
	bool silenced,
	Window::SessionController *controller = nullptr);

void SetSilencedById(
	not_null<Main::Session*> session,
	PeerId peerId,
	bool silenced,
	Window::SessionController *controller = nullptr);

void ClearLocalHistory(
	not_null<History*> history,
	Window::SessionController *controller = nullptr);

void ShowSilencedChatsBox(not_null<Window::SessionController*> controller);

class SilencedBar final {
public:
	SilencedBar(
		not_null<QWidget*> parent,
		not_null<Window::SessionController*> controller,
		not_null<History*> history);
	~SilencedBar();

	void raise();
	void finishAnimating();

	void setShadowGeometryPostprocess(Fn<QRect(QRect)> postprocess);

	void move(int x, int y);
	void resizeToWidth(int width);
	[[nodiscard]] int height() const;
	[[nodiscard]] rpl::producer<int> heightValue() const;

	[[nodiscard]] rpl::lifetime &lifetime() {
		return _wrap.lifetime();
	}

private:
	void setup(not_null<History*> history);
	void updateShadowGeometry(QRect wrapGeometry);

	const not_null<Window::SessionController*> _controller;
	const not_null<History*> _history;
	Ui::SlideWrap<> _wrap;
	std::unique_ptr<Ui::PlainShadow> _shadow;
	Fn<QRect(QRect)> _shadowGeometryPostprocess;

};

} // namespace Ayu::Silence
