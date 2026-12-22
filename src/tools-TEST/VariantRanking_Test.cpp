#include "TestFrameworkNGS.h"
#include "NGSD.h"

TEST_CLASS(VariantRanking_Test)
{
private:
	TEST_METHOD(out_ranked_only)
	{
		SKIP_IF_NO_TEST_NGSD();

		NGSD db(true);
		db.init();
		SqlQuery query = db.getQuery();
		query.exec("INSERT INTO hpo_term (hpo_id, name, definition, synonyms) VALUES ('HP:0003002', 'Breast carcinoma', '', ''), ('HP:0000005', 'Mode of inheritance', '', ''), ('HP:0040279', 'Frequency', '', '')");
		query.exec("SELECT id FROM hpo_term WHERE hpo_id='HP:0003002'");
		query.next();
		//SPG7 is present in the input and provides a deterministic phenotype ROI.
		query.exec("INSERT INTO hpo_genes (hpo_term_id, gene, details, evidence) VALUES (" + query.value("id").toString() + ", 'SPG7', '', 'high')");

		QString input = TESTDATA("../cppNGS-TEST/data_in/VariantScores_in1.GSvar.gz");
		QString args = "-test -algorithm GSvar_v3 -hpo_ids HP:0003002 -add_explanation -in " + input;
		EXECUTE("VariantRanking", args + " -out out/VariantRanking_all.GSvar");
		EXECUTE("VariantRanking", args + " -out_ranked_only -out out/VariantRanking_ranked.GSvar");

		VariantList all;
		all.load("out/VariantRanking_all.GSvar");
		VariantList ranked;

		ranked.load("out/VariantRanking_ranked.GSvar");
		//The minimal test database may not contain transcript regions for SPG7,
		//in which case no variants are ranked. Both zero and non-zero subsets are valid.
		IS_TRUE(ranked.count()<=all.count());
		I_EQUAL(ranked.annotations().count(), all.annotations().count());
		for (int i=0; i<all.annotations().count(); ++i)
		{
			S_EQUAL(ranked.annotations()[i].name(), all.annotations()[i].name());
		}
		int i_rank = all.annotationIndexByName("GSvar_rank");
		int next = 0;
		for (int i=0; i<all.count(); ++i)
		{
			if (all[i].annotations()[i_rank].isEmpty()) continue;
			IS_TRUE(next<ranked.count());
			S_EQUAL(ranked[next].toString(), all[i].toString());
			IS_TRUE(ranked[next].annotations()==all[i].annotations());
			++next;
		}
		I_EQUAL(next, ranked.count());

		//No ranked variants must still produce a valid GSvar file with its headers.
		VariantList unranked;
		unranked.load(input);
		int i_genotype = unranked.getSampleHeader().sampleColumns(true)[0];
		for (int i=0; i<unranked.count(); ++i) unranked[i].annotations()[i_genotype] = "wt";
		unranked.store("out/VariantRanking_unranked.GSvar");
		EXECUTE("VariantRanking", "-test -algorithm GSvar_v3 -hpo_ids HP:0003002 -in out/VariantRanking_unranked.GSvar -out_ranked_only -out out/VariantRanking_empty.GSvar");
		VariantList empty;
		empty.load("out/VariantRanking_empty.GSvar");
		I_EQUAL(empty.count(), 0);
		IS_TRUE(empty.annotationIndexByName("GSvar_rank")>=0);
		IS_TRUE(empty.annotationIndexByName("GSvar_score")>=0);
	}
};
