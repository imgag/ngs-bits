#include "aiDivaMeta.h"
#include "Exceptions.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <cmath>

aiDivaMeta::aiDivaMeta(const LlmClient::Config& config)
	: client_(config)
{
}

QJsonObject aiDivaMeta::inputObject(const QString& sex, double age, const PhenotypeList& phenotypes, const VariantList& variants, const QString& sample)
{
	QString normalized_sex = sex.trimmed().toLower();
	if (normalized_sex!="male" && normalized_sex!="female" && normalized_sex!="unknown") THROW(ArgumentException, "Sex must be male, female or unknown");
	if (!std::isfinite(age) || age<0) THROW(ArgumentException, "Age must be a non-negative number of years");
	QJsonArray terms;
	for (const Phenotype& phenotype : phenotypes)
	{
		if (phenotype.name().trimmed().isEmpty()) THROW(ArgumentException, "Phenotype names are required");
		terms.append(QString::fromUtf8(phenotype.name()));
	}
	if (terms.isEmpty()) THROW(ArgumentException, "At least one phenotype is required");
	const int consequence_column = variants.annotationIndexByName("coding_and_splicing");
	const SampleHeaderInfo samples = variants.getSampleHeader();
	int genotype_column = -1;
	if (!sample.isEmpty()) genotype_column = samples.infoByID(sample).column_index;
	else if (samples.size()==1) genotype_column = samples.first().column_index;
	else
	{
		const QList<int> affected = samples.sampleColumns(true);
		if (affected.size()!=1) THROW(ArgumentException, "Specify the patient sample for a variant list with multiple affected samples or no affected sample");
		genotype_column = affected.first();
	}
	if (genotype_column<0) THROW(ArgumentException, "A germline genotype column is required");
	QJsonArray candidates;
	for (int i=0; i<variants.count(); ++i)
	{
		const Variant& variant = variants[i];
		if (genotype_column>=variant.annotations().size() || consequence_column>=variant.annotations().size()) THROW(ArgumentException, "Variant annotations are incomplete");
		const QByteArray gt = variant.annotations()[genotype_column].trimmed();
		if (gt=="wt" || gt.isEmpty() || gt=="n/a" || gt=="./." || gt==".") continue;
		QString genotype;
		if (gt=="het") genotype = "heterozygous";
		else if (gt=="hom") genotype = "homozygous";
		else if (gt=="hemi") genotype = "hemizygous";
		else THROW(ArgumentException, "Unsupported patient genotype: " + gt);
		//Deduplicate transcripts within each variant, preserving separate variants in the same gene.
		QSet<QByteArray> seen;
		const auto transcripts = variant.transcriptAnnotations(consequence_column);
		if (transcripts.isEmpty()) THROW(ArgumentException, "Candidate variant has no transcript consequences");
		for (const VariantTranscript& transcript : transcripts)
		{
			if (transcript.gene.isEmpty() || transcript.type.isEmpty()) THROW(ArgumentException, "Candidate gene and consequence are required");
			const QByteArray key = transcript.gene + ':' + transcript.type;
			if (seen.contains(key)) continue;
			seen.insert(key);
			QString type = QString::fromUtf8(transcript.type);
			type.replace('_', ' ');
			candidates.append(QJsonObject{{"gene", QString::fromUtf8(transcript.gene)}, {"variant_type", type}, {"genotype", genotype}});
		}
	}
	return {{"patient", QJsonObject{{"age", age}, {"sex", normalized_sex}}}, {"phenotypes", terms}, {"candidate_genes", candidates}};
}

QJsonObject aiDivaMeta::rank(const QString& sex, double age, const PhenotypeList& phenotypes, const VariantList& variants, const QString& sample) const
{
	const QJsonObject input = inputObject(sex, age, phenotypes, variants, sample);
	QSet<QString> genes;
	for (const QJsonValue& candidate : input.value("candidate_genes").toArray()) genes.insert(candidate.toObject().value("gene").toString());
	if (genes.size()<3) THROW(ArgumentException, "The aiDIVA prompt requires at least three distinct candidate genes");
	QFile file(":/Resources/aiDivaMeta_prompt.json");
	if (!file.open(QIODevice::ReadOnly)) THROW(FileAccessException, "Cannot open aiDIVA prompt resource");
	QJsonObject options = QJsonDocument::fromJson(file.readAll()).object();
	const QString system_prompt = options.take("messages").toArray().first().toObject().value("content").toString();
	options.remove("model");
	const auto response = client_.query(QString::fromUtf8(QJsonDocument(input).toJson(QJsonDocument::Compact)), system_prompt, options);
	if (response.finish_reason!="stop") THROW(FileParseException, "aiDIVA completion did not finish normally");
	QJsonParseError error;
	const QJsonDocument document = QJsonDocument::fromJson(response.text.toUtf8(), &error);
	if (error.error!=QJsonParseError::NoError || !document.isObject()) THROW(FileParseException, "Invalid aiDIVA JSON response");
	const QJsonObject result = document.object();
	const QJsonArray ranked = result.value("ranked_genes").toArray();
	if (result.size()!=1 || ranked.size()!=3) THROW(FileParseException, "aiDIVA response must contain three ranked genes");
	QSet<QString> selected;
	for (int i=0; i<ranked.size(); ++i)
	{
		const QJsonObject entry = ranked[i].toObject();
		const QString gene = entry.value("gene_name").toString();
		const int confidence = entry.value("confidence").toInt(-1);
		if (entry.size()!=4 || entry.value("rank").toInt(-1)!=i+1 || !genes.contains(gene) || selected.contains(gene)
			|| entry.value("explanation").toString().trimmed().isEmpty() || confidence<1 || confidence>5)
		{
			THROW(FileParseException, "Invalid aiDIVA gene ranking");
		}
		selected.insert(gene);
	}
	return result;
}
