#ifndef LLMCREDENTIALS_H
#define LLMCREDENTIALS_H

#include <QByteArray>
#include <QString>

/// This class handles the retrieval process for LLM credentials stored in the server config file
class LlmCredentials
{
public:
	/// Look up the unique value of a local or frontier _model setting.
	/// Returns compact JSON, or an empty byte array for missing, ambiguous or invalid configurations.
	static QByteArray jsonByName(const QString& llm_name);

private:
	LlmCredentials() = delete;
};

#endif // LLMCREDENTIALS_H
