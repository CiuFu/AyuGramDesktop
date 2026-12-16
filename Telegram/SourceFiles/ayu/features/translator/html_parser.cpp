// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/translator/html_parser.h"

#include "lang/lang_text_entity.h"

#include <algorithm>
#include <QtCore/QRegularExpression>

namespace Ayu::Translator::Html {
namespace {

[[nodiscard]] bool IsAsciiAlpha(QChar ch) {
	const auto code = ch.unicode();
	return (code >= 'a' && code <= 'z') || (code >= 'A' && code <= 'Z');
}

[[nodiscard]] bool IsAsciiAlphaNum(QChar ch) {
	const auto code = ch.unicode();
	return IsAsciiAlpha(ch) || (code >= '0' && code <= '9');
}

[[nodiscard]] bool IsAsciiIdent(QChar ch) {
	return IsAsciiAlphaNum(ch) || (ch.unicode() == '_');
}

[[nodiscard]] bool ConflictsWithLinkEntity(EntityType type) {
	switch (type) {
	case EntityType::Url:
	case EntityType::CustomUrl:
	case EntityType::Email:
	case EntityType::Phone:
	case EntityType::BankCard:
	case EntityType::TonAddress:
	case EntityType::Hashtag:
	case EntityType::Cashtag:
	case EntityType::Mention:
	case EntityType::MentionName:
	case EntityType::BotCommand:
	case EntityType::Code:
	case EntityType::Pre:
	case EntityType::CustomEmoji:
		return true;
	default:
		return false;
	}
}

[[nodiscard]] bool IsRestorableLinkEntity(EntityType type) {
	switch (type) {
	case EntityType::Url:
	case EntityType::CustomUrl:
	case EntityType::Email:
	case EntityType::Phone:
	case EntityType::BankCard:
	case EntityType::TonAddress:
	case EntityType::Hashtag:
	case EntityType::Cashtag:
	case EntityType::Mention:
	case EntityType::MentionName:
	case EntityType::BotCommand:
		return true;
	default:
		return false;
	}
}

[[nodiscard]] bool HasConflictingEntity(
		const EntitiesInText &entities,
		int offset,
		int length) {
	const auto end = offset + length;
	for (const auto &entity : entities) {
		if (!ConflictsWithLinkEntity(entity.type())) {
			continue;
		}
		const auto existingEnd = entity.offset() + entity.length();
		if (offset < existingEnd && entity.offset() < end) {
			return true;
		}
	}
	return false;
}

void SortEntities(EntitiesInText &entities) {
	std::stable_sort(
		entities.begin(),
		entities.end(),
		[](const EntityInText &a, const EntityInText &b) {
			if (a.offset() != b.offset()) {
				return a.offset() < b.offset();
			}
			return a.length() > b.length();
		});
}

[[nodiscard]] bool HasValidBoundary(
		const QString &text,
		int pos,
		int length,
		EntityType type) {
	const auto end = pos + length;
	const auto hasPrev = (pos > 0);
	const auto hasNext = (end < text.size());
	const auto prev = hasPrev ? text.at(pos - 1) : QChar();
	const auto next = hasNext ? text.at(end) : QChar();
	switch (type) {
	case EntityType::Mention:
		if (hasPrev
			&& (IsAsciiIdent(prev)
				|| prev.unicode() == '-'
				|| prev.unicode() == '+')) {
			return false;
		}
		return !hasNext || !IsAsciiIdent(next);
	case EntityType::BotCommand:
		if (hasPrev
			&& (IsAsciiIdent(prev)
				|| prev.unicode() == '/'
				|| prev.unicode() == ':')) {
			return false;
		}
		return !hasNext
			|| (!IsAsciiIdent(next) && next.unicode() != '@');
	case EntityType::Url:
		if (hasPrev
			&& (IsAsciiAlphaNum(prev)
				|| prev.unicode() == '-'
				|| prev.unicode() == '_'
				|| prev.unicode() == '.'
				|| prev.unicode() == '/')) {
			return false;
		}
		return !hasNext
			|| (!IsAsciiIdent(next)
				&& next.unicode() != '/'
				&& next.unicode() != '?'
				&& next.unicode() != '#');
	case EntityType::Email:
		if (hasPrev
			&& (IsAsciiIdent(prev)
				|| prev.unicode() == '.'
				|| prev.unicode() == '-'
				|| prev.unicode() == '+')) {
			return false;
		}
		return !hasNext
			|| (!IsAsciiIdent(next) && next.unicode() != '-');
	case EntityType::Hashtag:
	case EntityType::Cashtag:
		if (hasPrev && IsAsciiIdent(prev)) {
			return false;
		}
		if (!hasNext) {
			return true;
		}
		return IsAsciiIdent(text.at(end - 1))
			? !IsAsciiIdent(next)
			: !next.isLetterOrNumber();
	case EntityType::Phone:
	case EntityType::BankCard:
	case EntityType::TonAddress:
		return (!hasPrev || !IsAsciiAlphaNum(prev))
			&& (!hasNext || !IsAsciiAlphaNum(next));
	case EntityType::CustomUrl:
	case EntityType::MentionName: {
		const auto first = text.at(pos);
		const auto last = text.at(end - 1);
		if (hasPrev && IsAsciiAlphaNum(first) && IsAsciiAlphaNum(prev)) {
			return false;
		}
		if (hasNext && IsAsciiAlphaNum(last) && IsAsciiAlphaNum(next)) {
			return false;
		}
		return true;
	}
	default:
		return false;
	}
}

[[nodiscard]] int CountChar(QStringView view, char16_t target) {
	auto count = 0;
	for (const auto ch : view) {
		if (ch.unicode() == target) {
			++count;
		}
	}
	return count;
}

void ParseFallbackLinkEntities(TextWithEntities &result) {
	static const auto kUrlRe = QRegularExpression(
		uR"(https?://[A-Za-z0-9\-._~:/?#\[\]@!$&'()*+,;=%]+)"_q);
	static const auto kMentionRe = QRegularExpression(
		uR"(@[A-Za-z][A-Za-z0-9_]{0,31})"_q);
	auto added = false;

	auto urlIt = kUrlRe.globalMatch(result.text);
	while (urlIt.hasNext()) {
		const auto match = urlIt.next();
		const auto start = int(match.capturedStart());
		auto length = int(match.capturedLength());
		while (length > 0) {
			const auto view = QStringView(result.text).mid(start, length);
			const auto last = view.at(length - 1).unicode();
			if (last == '.'
				|| last == ','
				|| last == ';'
				|| last == ':'
				|| last == '!'
				|| last == '?'
				|| last == '\''
				|| last == '"') {
				--length;
			} else if (last == ')'
				&& CountChar(view, ')') > CountChar(view, '(')) {
				--length;
			} else if (last == ']'
				&& CountChar(view, ']') > CountChar(view, '[')) {
				--length;
			} else {
				break;
			}
		}
		if (length <= 8
			|| !HasValidBoundary(result.text, start, length, EntityType::Url)
			|| HasConflictingEntity(result.entities, start, length)) {
			continue;
		}
		result.entities.push_back({ EntityType::Url, start, length });
		added = true;
	}

	auto mentionIt = kMentionRe.globalMatch(result.text);
	while (mentionIt.hasNext()) {
		const auto match = mentionIt.next();
		const auto start = int(match.capturedStart());
		const auto length = int(match.capturedLength());
		const auto last = result.text.at(start + length - 1);
		if (!IsAsciiAlphaNum(last)
			|| !HasValidBoundary(
				result.text,
				start,
				length,
				EntityType::Mention)
			|| HasConflictingEntity(result.entities, start, length)) {
			continue;
		}
		result.entities.push_back({ EntityType::Mention, start, length });
		added = true;
	}

	if (added) {
		SortEntities(result.entities);
	}
}

} // namespace

// yandex messes up HTML badly, so formatting removed for now

QString EntitiesToHtml(const TextWithEntities &text) {
	return text.text;
}

TextWithEntities HtmlToEntities(const QString &text) {
	auto result = tr::marked(text);

	// links parsing doesn't work actually as it's not even accounted in ParseEntities
	// todo: find a way to parse links
	TextUtilities::ApplyServerCleaning(result);
	TextUtilities::ParseEntities(
		result,
		TextParseLinks
			| TextParseMentions
			| TextParseHashtags
			| TextParseBotCommands);
	ParseFallbackLinkEntities(result);
	TextUtilities::Trim(result);

	return result;
}

void RestoreTranslatedLinkEntities(
		const TextWithEntities &original,
		TextWithEntities &translated) {
	if (original.entities.isEmpty() || translated.text.isEmpty()) {
		return;
	}
	auto added = false;
	for (const auto &entity : original.entities) {
		const auto type = entity.type();
		if (!IsRestorableLinkEntity(type)
			|| entity.offset() < 0
			|| entity.length() <= 0
			|| (entity.offset() + entity.length() > original.text.size())) {
			continue;
		}
		const auto token = original.text.mid(
			entity.offset(),
			entity.length()).trimmed();
		if (token.isEmpty()) {
			continue;
		}
		if ((type == EntityType::CustomUrl
				|| type == EntityType::MentionName)
			&& token.size() < 2
			&& IsAsciiAlphaNum(token.at(0))) {
			continue;
		}
		const auto findMatch = [&](Qt::CaseSensitivity cs) {
			auto from = qsizetype(0);
			while (from < translated.text.size()) {
				const auto pos = translated.text.indexOf(token, from, cs);
				if (pos < 0) {
					return -1;
				}
				const auto start = int(pos);
				const auto length = int(token.size());
				if (HasValidBoundary(translated.text, start, length, type)
					&& !HasConflictingEntity(
						translated.entities,
						start,
						length)) {
					return start;
				}
				from = pos + 1;
			}
			return -1;
		};
		auto found = findMatch(Qt::CaseSensitive);
		if (found < 0
			&& type != EntityType::CustomUrl
			&& type != EntityType::MentionName) {
			found = findMatch(Qt::CaseInsensitive);
		}
		if (found >= 0) {
			translated.entities.push_back({
				type,
				found,
				int(token.size()),
				entity.data(),
			});
			added = true;
		}
	}
	if (added) {
		SortEntities(translated.entities);
	}
}

} // namespace Ayu::Translator::Html
