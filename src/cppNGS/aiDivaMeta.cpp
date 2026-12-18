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

QJsonObject aiDivaMeta::inputObject(const QString& sex, int age, const PhenotypeList& phenotypes, const VariantList& variants)
{
	//check input
	QString normalized_sex = sex.trimmed().toLower();
	if (normalized_sex!="male" && normalized_sex!="female" && normalized_sex!="unknown") THROW(ArgumentException, "Sex must be male, female or unknown");

	if (age<0 || age>150) THROW(ArgumentException, "Age must be between 0 and 150!");

	QJsonArray terms;
	for (const Phenotype& phenotype : phenotypes)
	{
		QString name = phenotype.name().trimmed();
		if (name.isEmpty()) continue;

		terms.append(name);
	}
	if (terms.isEmpty()) THROW(ArgumentException, "At least one HPO phenotype is required");

	//get column indices
	int consequence_column = variants.annotationIndexByName("coding_and_splicing");
	int genotype_column = variants.getSampleHeader().infoByStatus(true).column_index;

	//create JSON
	QJsonArray candidates;
	for (int i=0; i<variants.count(); ++i)
	{
		const Variant& variant = variants[i];
		if (genotype_column>=variant.annotations().size() || consequence_column>=variant.annotations().size()) THROW(ArgumentException, "Genotype column of coding_and_splicing column not for for variant " + variant.toString());

		QString genotype;
		QByteArray gt = variant.annotations()[genotype_column].trimmed();
		if (gt=="het") genotype = "heterozygous";
		else if (gt=="hom") genotype = "homozygous";
		else if (gt=="hemi") genotype = "hemizygous";
		else THROW(ArgumentException, "Unsupported patient genotype: " + gt);

		//determine max consequence transcript //TODO for each gene?
		const auto transcripts = variant.transcriptAnnotations(consequence_column);
		if (transcripts.isEmpty()) THROW(ArgumentException, "Candidate variant has no transcript consequences: " + variant.toString());
		auto max = std::max_element(transcripts.cbegin(), transcripts.cend(),
								   [&](const VariantTranscript& a, const VariantTranscript& b)
								   {
									   return a.impact < b.impact;
								   });

		QString type = QString::fromUtf8(max->type);
		type.replace('_', ' ');
		candidates.append(QJsonObject{{"gene", QString::fromUtf8(max->gene)}, {"variant_type", type}, {"genotype", genotype}});
	}
	return {{"patient", QJsonObject{{"age", age}, {"sex", normalized_sex}}}, {"phenotypes", terms}, {"candidate_genes", candidates}};
}

QJsonObject aiDivaMeta::rank(const QString& sex, int age, const PhenotypeList& phenotypes, const VariantList& variants) const
{
	const QJsonObject input = inputObject(sex, age, phenotypes, variants);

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

//TODO Marc: handle comp-het?
//TODO Marc: add exon/intron number or cDNA bin!?
