// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/ayu_settings.h"
#include "spellcheck/spellcheck_types.h"

#include <QtCore/QString>
#include <optional>

class HistoryItem;
struct HistoryMessageMarkupButton;

namespace Ayu::Translator {

[[nodiscard]] QString PrepareInlineButtonTextForTranslation(
	const HistoryMessageMarkupButton &button);

[[nodiscard]] bool IsTranslatableInlineButton(
	const HistoryMessageMarkupButton &button);

[[nodiscard]] bool HasTranslatableInlineButtons(
	not_null<const HistoryItem*> item);

[[nodiscard]] QString CollectInlineButtonsTextForRecognition(
	not_null<const HistoryItem*> item);

[[nodiscard]] QString NormalizeTranslatedInlineButtonText(
	const HistoryMessageMarkupButton &button,
	const QString &translated);

[[nodiscard]] std::optional<QString> LookupInlineButtonCache(
	TranslationProvider provider,
	LanguageId to,
	const QString &text);

void StoreInlineButtonCache(
	TranslationProvider provider,
	LanguageId to,
	const QString &text,
	const QString &translated);

void ResetInlineButtonCache();

} // namespace Ayu::Translator
