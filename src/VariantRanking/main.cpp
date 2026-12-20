#include "ToolBase.h"
#include "VariantScores.h"
#include "NGSD.h"
#include "Log.h"
#include "FilterCascade.h"

class ConcreteTool
	: public ToolBase
{
	Q_OBJECT

public:
	ConcreteTool(int& argc, char *argv[])
		: ToolBase(argc, argv)
	{
	}

	virtual void setup()
	{
		setDescription("Ranks small variants in the context of a patients phenotype using an evidence-based model.");
		addInfile("in", "Input variant list in GSvar format.", false);
		addString("hpo_ids", "Comma-separated list of HPO identifiers.", false);
		addOutfile("out", "Output variant list in GSvar format with rank/score columns.", false);
		QStringList algoriths;
		foreach(QByteArray algorithm,VariantScores::algorithms()) algoriths << algorithm;
		addEnum("algorithm", "Algorithm used for ranking.", false, algoriths);
		//optional
		addFlag("add_explanation", "Add a third output column with an explanation how that score was calculated.");
		addFlag("out_ranked_only", "Write only variants with a calculated rank. Scores, ranks and variant order are unchanged.");
		addFlag("skip_ngsd_classifications", "Do not use variant classifications from NGSD.");
		addFlag("test", "Uses the test database instead of on the production database.");
		addFlag("debug", "Adds debug output to STDOUT.");

		changeLog(2027,  1,  1, "Implementation of v3.");
		changeLog(2023,  5,  5, "Implementation of v2.");
		changeLog(2020, 11, 20, "Implementation of v1.");
	}

	virtual void main()
	{
		//init
		QStringList hpo_ids = getString("hpo_ids").split(",");
		QByteArray algorithm = getEnum("algorithm").toUtf8();
		bool add_explanation = getFlag("add_explanation");
		NGSD db(getFlag("test"));
		bool debug = getFlag("debug");
		QTextStream out(stdout);

		//load variants
		QElapsedTimer timer;
		timer.start();
		QString in = getInfile("in");
		VariantList variants;
		variants.disableStringPooling();
		variants.load(in);
		if (debug)
		{
			out << "Loading GSvar took: " << Helper::elapsedTime(timer) << Qt::endl;
			timer.restart();
		}

		//get HPO regions from NGSD
		QHash<QByteArray, BedFile> gene2region_cache;
		QHash<Phenotype, BedFile> phenotype_rois;
		foreach(QString hpo_id, hpo_ids)
		{
			hpo_id = hpo_id.trimmed();
			if (hpo_id.isEmpty()) continue;
			
			//determine phenotype
			int term_id = db.phenotypeIdByAccession(hpo_id.toUtf8(), false);
			if (term_id==-1)
			{
				Log::warn("No HPO phenotype with accession '" + hpo_id + "' found in NGSD!");
				continue;
			}
			
			//pheno > genes > roi
			BedFile roi;
			GeneSet genes = db.phenotypeToGenes(term_id, true);
			for (const QByteArray& gene : std::as_const(genes))
			{
				if (!gene2region_cache.contains(gene))
				{
					gene2region_cache[gene] = db.geneToRegions(gene, Transcript::ENSEMBL, "gene", true);
				}
				roi.add(gene2region_cache[gene]);
			}
			roi.extend(5000);
			roi.merge();

			phenotype_rois[db.phenotype(term_id)] = roi;
		}
		if (debug)
		{
			out << "Getting HPO regions from NGSD took: " << Helper::elapsedTime(timer) << Qt::endl;
			timer.restart();
		}

		//rank
		VariantScores::Parameters parameters;
		parameters.use_ngsd_classifications = !getFlag("skip_ngsd_classifications");
		VariantScores::Result result = VariantScores::score(algorithm, variants, phenotype_rois, parameters);
		VariantScores::annotate(variants, result, add_explanation);
		if (debug)
		{
			out << "Ranking took: " << Helper::elapsedTime(timer) << Qt::endl;
			timer.restart();
		}

		//store result
		if (getFlag("out_ranked_only"))
		{
			FilterResult ranked(variants.count(), false);
			for (int i=0; i<variants.count(); ++i)
			{
				ranked.flags()[i] = result.ranks[i]>0;
			}
			ranked.removeFlagged(variants);
		}
		variants.store(getOutfile("out"));
		if (debug)
		{
			out << "Storing GSvar took: " << Helper::elapsedTime(timer) << Qt::endl;
			timer.restart();
		}
	}
};

#include "main.moc"

int main(int argc, char *argv[])
{
	ConcreteTool tool(argc, argv);
	return tool.execute();
}
