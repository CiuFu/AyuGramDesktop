// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ayu_lang.h"

#include "ayu/ayu_settings.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "lang/lang_instance.h"
#include "storage/localstorage.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace {

constexpr auto kNotFoundStatusCode = 404;

constexpr auto kPostfixes = {
	"zero",
	"one",
	"two",
	"few",
	"many",
	"other"
};

// hard-coded languages
[[nodiscard]] QString MapLangId(const QString &id) {
	static const auto mapping = std::map<QString, QString>{
		{ u"pt-br"_q, u"pt"_q },
		{ u"zh-hans-beta"_q, u"zh-hans"_q },
		{ u"zh-hant-beta"_q, u"zh-hant"_q },
		{ u"zh-hans-raw"_q, u"zh-hans"_q },
		{ u"zh-hant-raw"_q, u"zh-hant"_q },
	};
	const auto i = mapping.find(id);
	return (i != mapping.end()) ? i->second : id;
}

[[nodiscard]] QString ResolveFallbackLangId() {
	const auto match = [](const QString &value) {
		const auto mapped = MapLangId(value).toLower();
		if (mapped.startsWith(u"zh-hans"_q)
			|| mapped.contains(u"zh-cn"_q)) {
			return u"zh-hans"_q;
		}
		if (mapped.startsWith(u"zh-hant"_q)
			|| mapped.contains(u"zh-tw"_q)
			|| mapped.contains(u"zh-hk"_q)) {
			return u"zh-hant"_q;
		}
		return QString();
	};
	if (const auto id = match(Lang::GetInstance().id()); !id.isEmpty()) {
		return id;
	}
	return match(Lang::GetInstance().baseId());
}

void ApplyBuiltinFallbacks(const QJsonObject &json) {
	const auto langId = ResolveFallbackLangId();
	const auto apply = [&](const QString &jsonKey, const QString &value) {
		if (json.contains(jsonKey)
			|| json.contains(jsonKey + u"_PC"_q)) {
			return;
		}
		const auto key = (u"ayu_"_q + jsonKey).toUtf8();
		Lang::GetInstance().resetValue(key);
		if (!value.isEmpty()) {
			Lang::GetInstance().applyValue(key, value.toUtf8());
		}
	};
	if (langId == u"zh-hans"_q) {
		apply(
			u"TranslateInlineButtons"_q,
			u"\u7ffb\u8bd1\u5185\u8054\u6309\u94ae"_q);
		apply(
			u"ContextTranslateInPlace"_q,
			u"\u7ffb\u8bd1\u6d88\u606f"_q);
		apply(
			u"SilenceChat"_q,
			u"\u9759\u9ed8\u63a5\u6536"_q);
		apply(
			u"UnsilenceChat"_q,
			u"\u6062\u590d\u63a5\u6536"_q);
		apply(
			u"SilencedChats"_q,
			u"\u5df2\u9759\u9ed8\u7684\u7fa4\u7ec4\u548c\u9891\u9053"_q);
		apply(
			u"SilencedChatsEmpty"_q,
			u"\u6682\u65e0\u5df2\u9759\u9ed8\u7684\u7fa4\u7ec4\u6216"
			u"\u9891\u9053\u3002"_q);
		apply(
			u"SilencedBarText"_q,
			u"\u6b64\u5bf9\u8bdd\u5df2\u9759\u9ed8\uff0c\u6682\u505c"
			u"\u63a5\u6536\u65b0\u6d88\u606f \u00b7 \u70b9\u51fb\u6062"
			u"\u590d\u63a5\u6536"_q);
		apply(
			u"SilenceChatToast"_q,
			u"\u5df2\u9759\u9ed8\u63a5\u6536\u5e76\u79fb\u5165\u5f52"
			u"\u6863"_q);
		apply(
			u"UnsilenceChatToast"_q,
			u"\u5df2\u6062\u590d\u63a5\u6536\u6b64\u5bf9\u8bdd\u7684"
			u"\u65b0\u6d88\u606f"_q);
		apply(
			u"ClearLocalHistory"_q,
			u"\u6e05\u9664\u672c\u5730\u5386\u53f2\u8bb0\u5f55"_q);
		apply(
			u"ClearLocalHistoryConfirm"_q,
			u"\u4ec5\u6e05\u9664\u672c\u673a\u7f13\u5b58\u7684\u804a"
			u"\u5929\u8bb0\u5f55\uff0c\u4e0d\u5f71\u54cd\u670d\u52a1"
			u"\u5668\u548c\u5176\u4ed6\u8bbe\u5907\u4e0a\u7684\u6d88"
			u"\u606f\u3002"_q);
		apply(
			u"ClearLocalHistoryToast"_q,
			u"\u5df2\u6e05\u9664\u672c\u5730\u5386\u53f2\u8bb0\u5f55"_q);
	} else if (langId == u"zh-hant"_q) {
		apply(
			u"TranslateInlineButtons"_q,
			u"\u7ffb\u8b6f\u5167\u806f\u6309\u9215"_q);
		apply(
			u"ContextTranslateInPlace"_q,
			u"\u7ffb\u8b6f\u8a0a\u606f"_q);
		apply(
			u"SilenceChat"_q,
			u"\u975c\u9ed8\u63a5\u6536"_q);
		apply(
			u"UnsilenceChat"_q,
			u"\u6062\u5fa9\u63a5\u6536"_q);
		apply(
			u"SilencedChats"_q,
			u"\u5df2\u975c\u9ed8\u7684\u7fa4\u7d44\u548c\u983b\u9053"_q);
		apply(
			u"SilencedChatsEmpty"_q,
			u"\u66ab\u7121\u5df2\u975c\u9ed8\u7684\u7fa4\u7d44\u6216"
			u"\u983b\u9053\u3002"_q);
		apply(
			u"SilencedBarText"_q,
			u"\u6b64\u5c0d\u8a71\u5df2\u975c\u9ed8\uff0c\u66ab\u505c"
			u"\u63a5\u6536\u65b0\u8a0a\u606f \u00b7 \u9ede\u64ca\u6062"
			u"\u5fa9\u63a5\u6536"_q);
		apply(
			u"SilenceChatToast"_q,
			u"\u5df2\u975c\u9ed8\u63a5\u6536\u4e26\u79fb\u5165\u5c01"
			u"\u5b58"_q);
		apply(
			u"UnsilenceChatToast"_q,
			u"\u5df2\u6062\u5fa9\u63a5\u6536\u6b64\u5c0d\u8a71\u7684"
			u"\u65b0\u8a0a\u606f"_q);
		apply(
			u"ClearLocalHistory"_q,
			u"\u6e05\u9664\u672c\u5730\u6b77\u53f2\u8a18\u9304"_q);
		apply(
			u"ClearLocalHistoryConfirm"_q,
			u"\u50c5\u6e05\u9664\u672c\u6a5f\u5feb\u53d6\u7684\u804a"
			u"\u5929\u8a18\u9304\uff0c\u4e0d\u5f71\u97ff\u4f3a\u670d"
			u"\u5668\u548c\u5176\u4ed6\u88dd\u7f6e\u4e0a\u7684\u8a0a"
			u"\u606f\u3002"_q);
		apply(
			u"ClearLocalHistoryToast"_q,
			u"\u5df2\u6e05\u9664\u672c\u5730\u6b77\u53f2\u8a18\u9304"_q);
	} else {
		apply(u"TranslateInlineButtons"_q, QString());
		apply(u"ContextTranslateInPlace"_q, QString());
		apply(u"SilenceChat"_q, QString());
		apply(u"UnsilenceChat"_q, QString());
		apply(u"SilencedChats"_q, QString());
		apply(u"SilencedChatsEmpty"_q, QString());
		apply(u"SilencedBarText"_q, QString());
		apply(u"SilenceChatToast"_q, QString());
		apply(u"UnsilenceChatToast"_q, QString());
		apply(u"ClearLocalHistory"_q, QString());
		apply(u"ClearLocalHistoryConfirm"_q, QString());
		apply(u"ClearLocalHistoryToast"_q, QString());
	}
}

} // namespace

AyuLanguage *AyuLanguage::instance = nullptr;

AyuLanguage::AyuLanguage() {
	Lang::GetInstance().idChanges(
	) | rpl::on_next([=] {
		reloadLanguage();
	}, _lifetime);
}

void AyuLanguage::init() {
	if (!instance) {
		instance = new AyuLanguage;
	}
	instance->loadCachedLanguage();
}

AyuLanguage *AyuLanguage::currentInstance() {
	return instance;
}

void AyuLanguage::reloadLanguage() {
	if (const auto reply = base::take(_chkReply)) {
		reply->abort();
	}
	_needFallback = false;
	loadCachedLanguage();
	Lang::GetInstance().notifyUpdated();
	fetchLanguage(Lang::GetInstance().id(), Lang::GetInstance().baseId());
}

QString AyuLanguage::getCacheDir() const {
	return cWorkingDir() + u"tdata/ayu/languages/"_q;
}

QString AyuLanguage::getCachePath(const QString &langId) const {
	return getCacheDir() + langId + u".json"_q;
}

void AyuLanguage::loadCachedLanguage() {
	const auto langPackId = Lang::GetInstance().id();
	const auto langPackBaseId = Lang::GetInstance().baseId();
	auto finalLangPackId = MapLangId(langPackId);

	if (finalLangPackId.isEmpty()) {
		finalLangPackId = langPackBaseId;
	}
	if (finalLangPackId.isEmpty()) {
		ApplyBuiltinFallbacks({});
		return;
	}

	const auto cachePath = getCachePath(finalLangPackId);
	auto file = QFile(cachePath);
	if (!file.exists()) {
		const auto basePath = getCachePath(langPackBaseId);
		if (!QFile::exists(basePath)) {
			ApplyBuiltinFallbacks({});
			return;
		}
		file.setFileName(basePath);
	}

	if (file.open(QIODevice::ReadOnly)) {
		const auto data = file.readAll();
		file.close();

		auto error = QJsonParseError();
		const auto doc = QJsonDocument::fromJson(data, &error);
		if (error.error == QJsonParseError::NoError) {
			LOG(("Loading cached AyuGram language: %1").arg(finalLangPackId));
			applyLanguageJson(doc);
			return;
		}
	}
	ApplyBuiltinFallbacks({});
}

void AyuLanguage::saveCachedLanguage(
		const QByteArray &json,
		const QString &langId) {
	const auto cacheDir = getCacheDir();
	QDir().mkpath(cacheDir);

	const auto cachePath = getCachePath(langId);
	auto file = QFile(cachePath);
	if (file.open(QIODevice::WriteOnly)) {
		file.write(json);
		file.close();
		LOG(("Cached AyuGram language: %1").arg(langId));
	}
}

void AyuLanguage::fetchLanguage(const QString &id, const QString &baseId) {
	if (AyuSettings::getInstance().reduceNetworkActivity()) {
		return;
	}
	const auto finalLangPackId = MapLangId(id);
	_currentLangId = finalLangPackId.isEmpty() ? baseId : finalLangPackId;

	const auto &proxySettings = Core::App().settings().proxy();
	auto networkProxy = QNetworkProxy(QNetworkProxy::DefaultProxy);
	if (proxySettings.isEnabled()) {
		const auto proxy = proxySettings.selected();
		if (proxy.type == MTP::ProxyData::Type::Socks5
			|| proxy.type == MTP::ProxyData::Type::Http) {
			networkProxy = ToNetworkProxy(ToDirectIpProxy(proxy));
		}
	}
	_networkManager.setProxy(networkProxy);

	// using `jsdelivr` since China (...and maybe other?) users have some problems with GitHub
	// https://crowdin.com/project/ayugram/discussions/6
	const auto requestId = _needFallback ? baseId : finalLangPackId;
	const auto url = QUrl(
		u"https://cdn.jsdelivr.net/gh/AyuGram/Languages@l10n_main/values/langs/%1/Shared.json"_q.arg(
			requestId));
	const auto reply = _networkManager.get(QNetworkRequest(url));
	_chkReply = reply;
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (_chkReply != reply) {
			return;
		}
		_chkReply = nullptr;
		fetchFinished(reply);
	});
}

void AyuLanguage::fetchFinished(not_null<QNetworkReply*> reply) {
	const auto langPackBaseId = Lang::GetInstance().baseId();
	const auto langPackId = Lang::GetInstance().id();
	const auto statusCode = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();

	if (statusCode == kNotFoundStatusCode
		&& !langPackId.isEmpty()
		&& !langPackBaseId.isEmpty()
		&& !_needFallback) {
		LOG(("AyuGram Language not found! Fallback to main language: %1...")
			.arg(langPackBaseId));
		_needFallback = true;
		fetchLanguage(QString(), langPackBaseId);
		return;
	} else if (reply->error() != QNetworkReply::NoError) {
		LOG(("AyuGram Language network error: %1").arg(reply->error()));
		return;
	}

	const auto result = reply->readAll().trimmed();
	auto error = QJsonParseError();
	const auto doc = QJsonDocument::fromJson(result, &error);
	if (error.error == QJsonParseError::NoError) {
		saveCachedLanguage(result, _currentLangId);
		applyLanguageJson(doc);
		Lang::GetInstance().notifyUpdated();
	} else {
		LOG(("Incorrect language JSON File."));
	}
}

void AyuLanguage::applyLanguageJson(const QJsonDocument &doc) {
	const auto json = doc.object();
	const auto pcSuffix = u"_PC"_q;
	for (const auto &brokenKey : json.keys()) {
		auto key = u"ayu_"_q + brokenKey;
		auto val = json.value(brokenKey).toString().replace(
			u"&amp;"_q,
			u"&"_q);

		if (key.endsWith(u"_Android"_q)) {
			continue;
		}

		for (const auto postfix : kPostfixes) {
			const auto suffix = u"_"_q + postfix;
			if (key.endsWith(suffix)) {
				key.chop(suffix.size());
				key += u"#"_q + postfix;
				break;
			}
		}

		if (key.endsWith(pcSuffix)) {
			key.chop(pcSuffix.size());
		}

		const auto hasD1 = val.contains(u"%1$d"_q);
		const auto hasD2 = val.contains(u"%2$d"_q);
		const auto hasS1 = val.contains(u"%1$s"_q);
		const auto hasS2 = val.contains(u"%2$s"_q);
		if (hasD1 && !hasD2) {
			val.replace(u"%1$d"_q, u"{count}"_q);
		} else if (hasD1 && hasD2) {
			val.replace(u"%1$d"_q, u"{count1}"_q);
			val.replace(u"%2$d"_q, u"{count2}"_q);
		} else if (hasS1 && !hasS2) {
			val.replace(u"%1$s"_q, u"{item}"_q);
		} else if (hasS1 && hasS2) {
			val.replace(u"%1$s"_q, u"{item1}"_q);
			val.replace(u"%2$s"_q, u"{item2}"_q);
		}

		Lang::GetInstance().resetValue(key.toUtf8());
		Lang::GetInstance().applyValue(key.toUtf8(), val.toUtf8());
	}
	ApplyBuiltinFallbacks(json);
	Lang::GetInstance().updatePluralRules();
}
