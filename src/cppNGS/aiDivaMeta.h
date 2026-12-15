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
	explicit aiDivaMeta(const LlmClient::Config& config);

	///Builds the prompt input. Age is in years. Sex is male, female or unknown.
	///Requires coding_and_splicing and GSvar genotypes (het/hom/hemi/wt).
	///An empty sample name selects the sole affected sample, or the sole sample.
	///Supply a prefiltered candidate list; reference and missing calls are omitted.
	static QJsonObject inputObject(const QString& sex, double age, const PhenotypeList& phenotypes, const VariantList& variants, const QString& sample = {});

	///Returns the validated ranked_genes object. Blocks; run off the GUI thread.
	QJsonObject rank(const QString& sex, double age, const PhenotypeList& phenotypes, const VariantList& variants, const QString& sample = {}) const;

private:
	LlmClient client_;
};

#endif // AIDIVAMETA_H
