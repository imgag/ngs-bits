#ifndef AIDIVAMETA_H
#define AIDIVAMETA_H

#include "cppNGS_global.h"
#include "LlmClient.h"
#include "PhenotypeList.h"
#include "VariantList.h"
#include <QJsonObject>

///LLM-based prioritization of candidate genes using the aiDIVA prompt.
class CPPNGSSHARED_EXPORT aiDivaMeta
{
public:
	aiDivaMeta(const LlmClient::Config& config);

	///Returns the validated ranked_genes object. Blocks; run off the GUI thread.
	QJsonObject rank(const QString& sex, int age, const PhenotypeList& phenotypes, const VariantList& variants) const;

	///Builds the prompt input JSON. Supply a prefiltered variant list.
	static QJsonObject inputObject(const QString& sex, int age, const PhenotypeList& phenotypes, const VariantList& variants);

private:
	LlmClient client_;

};

#endif // AIDIVAMETA_H
