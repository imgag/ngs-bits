#include "LlmCredentials.h"
#include "Settings.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

QByteArray LlmCredentials::jsonByName(const QString& llm_name)
{
	QString model = llm_name.trimmed();
	if (model.isEmpty()) return {};

	static const QRegularExpression model_key(R"(\A(llm_(?:frontier|local)(?:[1-9][0-9]*)?)_model\z)");
	QString prefix;
	QStringList keys = Settings::allKeys();
	for (const QString& key : keys)
	{
		auto match = model_key.match(key);
		if (!match.hasMatch() || Settings::string(key, true).trimmed() != model) continue;

		// duplicate prefixes are treated as invalid sets of credentials.
		if (!prefix.isEmpty()) return {};
		prefix = match.captured(1);
	}
	if (prefix.isEmpty()) return {};

	QString host = Settings::string(prefix + "_host", true).trimmed();
	QString port = Settings::string(prefix + "_port", true).trimmed();
	if (host.isEmpty() || port.toUShort() == 0) return {};

	QJsonObject credentials{
		{"host", host},
		{"port", port},
		{"model", model},
		{"api_key", Settings::string(prefix + "_api_key", true)}
	};
	return QJsonDocument(credentials).toJson(QJsonDocument::Compact);
}
