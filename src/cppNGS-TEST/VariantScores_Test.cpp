#include "TestFramework.h"
#include "VariantScores.h"

TEST_CLASS(VariantScores_Test)
{
private:

	TEST_METHOD(algorithms)
	{
		IS_TRUE(VariantScores::algorithms().count()>=1);
	}

	TEST_METHOD(description)
	{
		foreach(QByteArray algorithm, VariantScores::algorithms())
		{
			IS_FALSE(VariantScores::description(algorithm).isEmpty());
		}
	}

	TEST_METHOD(annotate)
	{
		VariantList variants;
		variants.addAnnotation("existing", "Existing annotation.");
		variants.append(Variant("chr1", 1, 1, "A", "C", QByteArrayList{"old"}));

		VariantScores::Result result;
		result.algorithm = "GSvar_v3";
		result.scores << 1.5;
		result.ranks << 1;
		result.score_explanations << QByteArrayList{"criterion: 1.5"};

		I_EQUAL(VariantScores::annotate(variants, result, true), 1);
		S_EQUAL(variants.annotations().at(0).name(), "GSvar_rank");
		S_EQUAL(variants.annotations().at(1).name(), "GSvar_score");
		S_EQUAL(variants.annotations().at(2).name(), "GSvar_score_explanations");
		S_EQUAL(variants.annotations().at(3).name(), "existing");
		S_EQUAL(variants[0].annotations().at(0), "1");
		S_EQUAL(variants[0].annotations().at(1), "1.50");
		S_EQUAL(variants[0].annotations().at(2), "criterion: 1.5");
		S_EQUAL(variants[0].annotations().at(3), "old");
	}

	TEST_METHOD(phenotype_gene_matching)
	{
		VariantList variants;
		variants.load(TESTDATA("data_in/VariantScores_in1.GSvar.gz"));
		//Ensure the fixture exercises scoring as well as pre-filtered variants.
		variants[0].annotations()[variants.annotationIndexByName("classification")] = "5";
		int i_gene = variants.annotationIndexByName("gene");
		int i_coding = variants.annotationIndexByName("coding_and_splicing");
		for (int i=0; i<variants.count(); ++i)
		{
			//The separate gene column must not determine HPO matches.
			variants[i].annotations()[i_gene] = "UNRELATED";
			QByteArray transcript = "OLD_SYMBOL:ENST00000247087.10:missense_variant:MODERATE:exon5/6:c.2803G>A:p.Ala935Thr:";
			QByteArray second_transcript = transcript;
			second_transcript.replace("OLD_SYMBOL", "SECOND");
			variants[i].annotations()[i_coding] = transcript + "," + second_transcript + "," + transcript;
		}
		VariantScores::Parameters parameters;
		QHash<Phenotype, GeneSet> phenotype_genes;
		IS_THROWN(ProgrammingException, VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters));
		Phenotype first("HP0003002", "Breast carcinoma");
		Phenotype second("HP0000001", "All");
		phenotype_genes[first] = GeneSet::createFromText("UNRELATED");
		VariantScores::Result baseline = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		phenotype_genes[first] = GeneSet::createFromText("OLD_SYMBOL");
		VariantScores::Result direct = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		phenotype_genes[first].insert("SECOND");
		VariantScores::Result multiple_genes = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		phenotype_genes[second] = GeneSet::createFromText("SECOND");
		VariantScores::Result multiple_phenotypes = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		int scored = 0;
		for (int i=0; i<variants.count(); ++i)
		{
			F_EQUAL(multiple_genes.scores[i], direct.scores[i]);
			if (baseline.scores[i]<0)
			{
				F_EQUAL(direct.scores[i], baseline.scores[i]);
				F_EQUAL(multiple_phenotypes.scores[i], baseline.scores[i]);
				continue;
			}
			++scored;
			F_EQUAL(direct.scores[i] - baseline.scores[i], 2.0);
			F_EQUAL(multiple_phenotypes.scores[i] - baseline.scores[i], 2.4);
		}
		IS_TRUE(scored>0);

		VariantList empty_genes = variants;
		for (int i=0; i<empty_genes.count(); ++i) empty_genes[i].annotations()[i_coding].clear();
		VariantScores::Result empty = VariantScores::score("GSvar_v3", empty_genes, phenotype_genes, parameters);
		phenotype_genes[first].clear();
		phenotype_genes[second].clear();
		VariantScores::Result empty_baseline = VariantScores::score("GSvar_v3", empty_genes, phenotype_genes, parameters);
		for (int i=0; i<variants.count(); ++i) F_EQUAL(empty.scores[i], empty_baseline.scores[i]);
		VariantScores::Result empty_sets = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		for (int i=0; i<variants.count(); ++i) F_EQUAL(empty_sets.scores[i], baseline.scores[i]);
	}

	TEST_METHOD(rank_GSvar_v3)
	{
		//construct phenotype gene set
		GeneSet genes;
		genes << "FGFR3" << "LETM1";
		Phenotype pheno("HP0003002", "Breast carcinoma");
		QHash<Phenotype, GeneSet> pheno_genes;
		pheno_genes[pheno] = genes;

		//load variants
		VariantList variants;
		variants.load(TESTDATA("data_in/VariantScores_in1.GSvar.gz"));

		//rank
		VariantScores::Parameters parameters;
		VariantScores::Result result = VariantScores::score("GSvar_v3", variants, pheno_genes, parameters);
		S_EQUAL(result.algorithm, "GSvar_v3");
		I_EQUAL(variants.count(), result.scores.count());
		I_EQUAL(variants.count(), result.score_explanations.count());
		I_EQUAL(variants.count(), result.ranks.count());
		for(int i=0; i<variants.count(); ++i)
		{
			QString var_str = variants[i].toString();
			if (var_str=="chr2:178740622-178740622 A>C")
			{
				F_EQUAL(result.scores[i], 6.5);
				I_EQUAL(result.ranks[i], 1);
			}
			if (var_str=="chr9:116958287-116958287 C>T")
			{
				F_EQUAL(result.scores[i], 6.5);
				I_EQUAL(result.ranks[i], 2);
			}
			if (var_str=="chr2:29455199-29455199 A>T")
			{
				F_EQUAL(result.scores[i], 6.0);
				I_EQUAL(result.ranks[i], 3);
			}
			if (var_str=="chr11:6638385-6638385 C>T")
			{
				F_EQUAL(result.scores[i], 6.0);
				I_EQUAL(result.ranks[i], 4);
			}
			if (var_str=="chr16:3639230-3639230 G>A")
			{
				F_EQUAL(result.scores[i], 6.0);
				I_EQUAL(result.ranks[i], 5);
			}
			if (var_str=="chr5:131925483-131925483 G>C")
			{
				F_EQUAL(result.scores[i], 5.5);
				I_EQUAL(result.ranks[i], 6);
			}
			if (var_str=="chr2:234737380-234737380 G>T")
			{
				F_EQUAL(result.scores[i], 2.0);
			}
			if (var_str=="chr14:106330070-106330070 G>A")
			{
				 F_EQUAL(result.scores[i], 1.0);
			}
			if (var_str=="chr7:100806448-100806448 C>G")
			{
				F_EQUAL(result.scores[i], 1.0);
			}
			if (var_str=="chr1:866511-866511 ->CCCT")
			{
				F_EQUAL(result.scores[i], -1.0);
			}
		}

		//check that score explanations sum matches score
		for(int i=0; i<result.scores.count(); ++i)
		{
			if (result.scores[i]>=0)
			{
				double score_sum = 0.0;
				QByteArrayList explanations = result.score_explanations[i];
				foreach(QByteArray explanation, explanations)
				{
					QByteArrayList tmp = (explanation+":").split(':');
					score_sum += Helper::toDouble(tmp[1], explanation, variants[i].toString());
				}

				F_EQUAL(score_sum, result.scores[i]);
			}
		}
	}

};
