#include "TestFramework.h"
#include "VariantScores.h"
#include "FilterCascade.h"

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
			second_transcript.replace("ENST00000247087.10", "ENST00000247088.1");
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

	TEST_METHOD(transcript_scoring)
	{
		VariantList variants;
		variants.load(TESTDATA("data_in/VariantScores_in1.GSvar.gz"));
		variants.resize(1);
		variants[0].annotations()[variants.annotationIndexByName("classification")] = "5";
		variants[0].annotations()[variants.getSampleHeader().sampleColumns(true)[0]] = "het";
		variants[0].annotations()[variants.annotationIndexByName("gene_info")].clear();
		int i_omim = variants.annotationIndexByName("OMIM", true, false);
		if (i_omim!=-1) variants[0].annotations()[i_omim].clear();
		variants[0].annotations()[variants.annotationIndexByName("SpliceAi")].clear();
		int i_coding = variants.annotationIndexByName("coding_and_splicing");
		QByteArray low = "FIRST:ENST00000247087.10:synonymous_variant:LOW:exon5/6:c.2803G>A:p.Ala935Thr:";
		QByteArray high = "SECOND:ENST00000247088.1:stop_gained:HIGH:exon5/6:c.2803G>A:p.Ala935Thr:";
		variants[0].annotations()[i_coding] = low;
		QHash<Phenotype, GeneSet> phenotype_genes;
		Phenotype first("HP0000001", "All");
		Phenotype second("HP0003002", "Breast carcinoma");
		phenotype_genes[first] = GeneSet();
		VariantScores::Parameters parameters;
		double baseline = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0];
		IS_TRUE(baseline>=0);
		variants[0].annotations()[i_coding] = low + "," + high;
		VariantScores::Result result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		F_EQUAL(result.scores[0], (baseline + 2.0));
		S_EQUAL(result.score_explanations[0][0], "[ENST00000247088.1]");

		//HPO evidence from one gene must not be combined with another gene's impact.
		phenotype_genes[first].insert("FIRST");
		result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		F_EQUAL(result.scores[0], (baseline + 2.0));
		S_EQUAL(result.score_explanations[0][0], "[ENST00000247087.10]");
		phenotype_genes[second].insert("SECOND");
		result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		F_EQUAL(result.scores[0], (baseline + 4.0));
		S_EQUAL(result.score_explanations[0][0], "[ENST00000247088.1]");

		//Transcripts of the same gene remain separate; only the winner is reported.
		high.replace("SECOND", "FIRST");
		variants[0].annotations()[i_coding] = low + "," + high;
		result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		F_EQUAL(result.scores[0], (baseline + 4.0));
		S_EQUAL(result.score_explanations[0][0], "[ENST00000247088.1]");
		IS_FALSE(result.score_explanations[0].contains("[ENST00000247087.10]"));

		//Tied transcripts produce one explanation block in annotation order.
		high.replace(":HIGH:", ":LOW:");
		variants[0].annotations()[i_coding] = low + "," + high;
		result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		F_EQUAL(result.scores[0], (baseline + 2.0));
		S_EQUAL(result.score_explanations[0][0], "[ENST00000247087.10]");
		IS_FALSE(result.score_explanations[0].contains("[ENST00000247088.1]"));
		I_EQUAL(VariantScores::annotate(variants, result, true), 1);
		S_EQUAL(variants[0].annotations()[variants.annotationIndexByName("GSvar_score_explanations")], result.score_explanations[0].join(" "));
	}

	TEST_METHOD(transcript_tags)
	{
		VariantList variants;
		variants.load(TESTDATA("data_in/VariantScores_in1.GSvar.gz"));
		variants.resize(1);
		variants[0].annotations()[variants.annotationIndexByName("classification")] = "5";
		variants[0].annotations()[variants.getSampleHeader().sampleColumns(true)[0]] = "het";
		variants[0].annotations()[variants.annotationIndexByName("SpliceAi")].clear();
		int i_coding = variants.annotationIndexByName("coding_and_splicing");
		QByteArray first = "TEST_GENE:ENST00000247087.10:missense_variant:MODERATE:exon5/6:c.2803G>A:p.Ala935Thr:";
		QByteArray second = first;
		second.replace("ENST00000247087.10", "ENST00000247088.1");
		variants[0].annotations()[i_coding] = first;
		QHash<Phenotype, GeneSet> phenotype_genes;
		phenotype_genes[Phenotype("HP0000001", "All")] = GeneSet();
		VariantScores::Parameters parameters;
		double baseline = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0];
		IS_TRUE(baseline>=0);
		//Individual flags, overlapping flags, unknown flags and legacy domain annotations.
		QByteArrayList tags{"", "GB", "UNKNOWN", "DOMAIN_MS", "EC", "GP", "GB&EC&GP", "MS", "MC", "GB&GP&EC&MS&MC"};
		QList<double> bonuses{0.0, 0.0, 0.0, 0.0, 0.3, 0.3, 0.3, 0.5, 0.5, 0.5};
		for (int i=0; i<tags.count(); ++i)
		{
			//Current GSvar has flags in field 8 and a separate Pfam field 9.
			variants[0].annotations()[i_coding] = first + tags[i] + ":PF00069";
			VariantScores::Result result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
			F_EQUAL(result.scores[0], (baseline + bonuses[i]));
			int relevance_count = 0;
			for (const QByteArray& explanation : result.score_explanations[0])
			{
				if (explanation.startsWith("transcript_relevance:")) ++relevance_count;
			}
			I_EQUAL(relevance_count, (bonuses[i]>0 ? 1 : 0));
		}
		//Empty Pfam and nonempty Pfam must give the same bonus.
		for (const QByteArray& suffix : QByteArrayList{"MS:", "MS:PF00069"})
		{
			variants[0].annotations()[i_coding] = first + suffix;
			F_EQUAL(VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0], (baseline + 0.5));
		}
		variants[0].annotations()[i_coding] = first + ":MS";
		F_EQUAL(VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0], baseline);
		//In the legacy eight-field format, field 8 is a domain, not a flag.
		variants[0].annotations()[i_coding] = first + "MS";
		F_EQUAL(VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0], baseline);
		//The bonus can select a transcript, but must not accumulate across transcripts.
		variants[0].annotations()[i_coding] = first + "EC:," + second + "MS:PF00069";
		VariantScores::Result result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		F_EQUAL(result.scores[0], (baseline + 0.5));
		S_EQUAL(result.score_explanations[0][0], "[ENST00000247088.1]");
		IS_TRUE(result.score_explanations[0].contains("transcript_relevance:0.5"));
		//A lower-impact tagged transcript must not donate its bonus to the winner.
		second.replace(":MODERATE:", ":LOW:");
		variants[0].annotations()[i_coding] = first + ":," + second + "MS:";
		result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		F_EQUAL(result.scores[0], baseline);
		S_EQUAL(result.score_explanations[0][0], "[ENST00000247087.10]");
		IS_FALSE(result.score_explanations[0].contains("transcript_relevance:0.5"));
	}

	TEST_METHOD(spliceai_impact)
	{
		VariantList variants;
		variants.load(TESTDATA("data_in/VariantScores_in1.GSvar.gz"));
		variants.resize(1);
		variants[0].annotations()[variants.annotationIndexByName("classification")] = "5";
		variants[0].annotations()[variants.getSampleHeader().sampleColumns(true)[0]] = "het";
		int i_coding = variants.annotationIndexByName("coding_and_splicing");
		int i_spliceai = variants.annotationIndexByName("SpliceAi");
		variants[0].annotations()[i_coding] = "TEST_GENE:ENST00000247087.10:synonymous_variant:LOW:exon5/6:c.2803G>A:p.Ala935Thr:";
		variants[0].annotations()[variants.annotationIndexByName("gene_info")].clear();
		int i_omim = variants.annotationIndexByName("OMIM", true, false);
		if (i_omim!=-1) variants[0].annotations()[i_omim].clear();
		variants[0].annotations()[i_spliceai].clear();
		QHash<Phenotype, GeneSet> phenotype_genes;
		phenotype_genes[Phenotype("HP0000001", "All")] = GeneSet();
		VariantScores::Parameters parameters;
		double baseline = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0];
		IS_TRUE(baseline>=0);
		//Exercise each delta score and both inclusive cutoffs; positions must be ignored.
		for (int field=1; field<=4; ++field)
		{
			for (double delta : {0.0, 0.49, 0.5, 0.79, 0.8, 1.0})
			{
				QByteArrayList parts = QByteArray("TEST_GENE|0|0|0|0|6|-15|-2|14").split('|');
				parts[field] = QByteArray::number(delta);
				double expected_increase = delta>=0.8 ? 2.0 : (delta>=0.5 ? 1.0 : 0.0);
				for (const QByteArray& symbol : QByteArrayList{"TEST_GENE", "TEST_GENE_ENST00000367618"})
				{
					parts[0] = symbol;
					variants[0].annotations()[i_spliceai] = parts.join('|');
					F_EQUAL(VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0], (baseline + expected_increase));
				}
			}
		}
		//Entries for genes without an annotated transcript do not contribute.
		variants[0].annotations()[i_spliceai] = "TEST_GENE|0.5|0|0|0|6|-15|-2|14,OTHER|0|0|0.8|0|6|-15|-2|14,OTHER|0.8|0|0|0|6|-15|-2|14";
		F_EQUAL(VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0], (baseline + 1.0));
		//Repeated entries for an annotated gene must not accumulate impact points.
		variants[0].annotations()[i_spliceai].replace("OTHER", "TEST_GENE");
		F_EQUAL(VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0], (baseline + 2.0));
		variants[0].annotations()[i_coding].replace(":LOW:", ":HIGH:");
		variants[0].annotations()[i_spliceai] = "TEST_GENE|0.5|0|0|0|6|-15|-2|14";
		F_EQUAL(VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters).scores[0], (baseline + 2.0));

		//A prediction naming the second transcript also applies to the first transcript.
		QByteArray first = "TEST_GENE:ENST00000247087.10:synonymous_variant:LOW:exon5/6:c.2803G>A:p.Ala935Thr:";
		QByteArray second = "TEST_GENE:ENST00000367618:missense_variant:MODERATE:exon5/6:c.2803G>A:p.Ala935Thr:";
		variants[0].annotations()[i_coding] = first + "," + second;
		variants[0].annotations()[i_spliceai] = "TEST_GENE_ENST00000367618|0.8|0|0|0|44|276|-128|-2,OTHER_ENST00000247087|1|0|0|0|44|276|-128|-2";
		VariantScores::Result result = VariantScores::score("GSvar_v3", variants, phenotype_genes, parameters);
		F_EQUAL(result.scores[0], (baseline + 2.0));
		S_EQUAL(result.score_explanations[0][0], "[ENST00000247087.10]");
		IS_FALSE(result.score_explanations[0].contains("[ENST00000367618]"));

		//The splice prefilter must parse the same GSvar format.
		FilterSpliceEffect filter;
		filter.setString("MaxEntScan", "LOW");
		filter.setDouble("SpliceAi", 0.5);
		filter.setBool("splice_site_only", false);
		variants[0].annotations()[i_spliceai] = "TEST_GENE_ENST00000367618|0|0|0|0|44|276|-128|-2";
		FilterResult passing(variants.count());
		filter.apply(variants, passing);
		IS_FALSE(passing.passing(0));
		for (int field=1; field<=4; ++field)
		{
			QByteArrayList parts = QByteArray("TEST_GENE_ENST00000367618|0|0|0|0|44|276|-128|-2").split('|');
			parts[field] = "0.8";
			variants[0].annotations()[i_spliceai] = parts.join('|');
			passing = FilterResult(variants.count());
			filter.apply(variants, passing);
			IS_TRUE(passing.passing(0));
			filter.setBool("splice_site_only", true);
			passing = FilterResult(variants.count());
			filter.apply(variants, passing);
			I_EQUAL(passing.passing(0), (field==2 || field==4));
			filter.setBool("splice_site_only", false);
		}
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
					if (explanation.startsWith('[')) continue;
					QByteArrayList tmp = (explanation+":").split(':');
					score_sum += Helper::toDouble(tmp[1], explanation, variants[i].toString());
				}

				F_EQUAL(score_sum, result.scores[i]);
			}
		}
	}

};
