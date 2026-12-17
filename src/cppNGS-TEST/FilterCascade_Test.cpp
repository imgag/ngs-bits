#include "TestFramework.h"
#include "FilterCascade.h"
TEST_CLASS(FilterCascade_Test)
{
private:
	TEST_METHOD(Parameter_nonEmpty)
	{
		struct TestGenes : FilterGenes { using FilterBase::getStringList; };
		TestGenes genes;
		IS_TRUE(genes.getStringList("genes").isEmpty());
		IS_THROWN(ArgumentException, genes.setStringList("genes", {"TP53", ""}));
		IS_THROWN(ArgumentException, genes.setStringList("genes", {""}));
		genes.setStringList("genes", {"TP53", " "});
		X_EQUAL(genes.getStringList("genes"), QStringList({"TP53", " "}));
		genes.setStringList("genes", {});
		IS_TRUE(genes.getStringList("genes").isEmpty());

		struct TestColumn : FilterColumnMatchRegexp { using FilterBase::getString; };
		TestColumn column;
		S_EQUAL(column.getString("column"), "column");
		S_EQUAL(column.getString("pattern"), "string");
		IS_THROWN(ArgumentException, column.setString("column", ""));
		column.setString("column", " ");
		S_EQUAL(column.getString("column"), " ");
		column.setString("column", " gene ");
		S_EQUAL(column.getString("column"), " gene ");
	}

	/********************************************* Filter factory *********************************************/
	TEST_METHOD(genericParameters)
	{
		auto genes = FilterFactory::create("Genes", {"genes=TP53"});
		IS_TRUE(genes->parameters().first().type() == ParameterType::STRINGLIST);
		X_EQUAL(genes->parameters().first().value().value<QByteArrayList>(), QByteArrayList({"TP53"}));
		genes->overrideConstraint("genes", "valid", "TP53");
		IS_THROWN(ArgumentException, genes->setStringList("genes", {"BRCA1"}));
		IS_THROWN(ArgumentException, genes->overrideConstraint("genes", "valid", "BRCA1"));
		X_EQUAL(genes->parameters().first().value().value<QByteArrayList>(), QByteArrayList({"TP53"}));
		S_EQUAL(genes->parameters().first().constraints().value(ConstraintType::ALLOWED_VALUES).toByteArray(), "TP53");
		IS_THROWN(ArgumentException, genes->overrideConstraint("genes", "unknown", ""));
		for (const QString& spelling : QStringList({"not_empty", "non-empty"}))
		{
			genes->overrideConstraint("genes", spelling, "");
			IS_THROWN(ArgumentException, genes->setStringList("genes", {""}));
		}
		genes->setStringList("genes", {});

		auto text = FilterFactory::create("Text search");
		S_EQUAL(text->parameters().first().value().toByteArray(), "string");
		for (const QString& spelling : QStringList({"not_empty", "non-empty"}))
		{
			text->overrideConstraint("term", spelling, "");
			IS_THROWN(ArgumentException, text->setString("term", ""));
		}
		IS_THROWN(ArgumentException, FilterFactory::create("Allele frequency", {"max_af=-1"}));
		IS_THROWN(ArgumentException, FilterFactory::create("Column match", {"column="}));
	}

	TEST_METHOD(parameterSerialization)
	{
		FilterCascade filters;
		filters.add(FilterFactory::create("Genes", {"genes=TP53,BRCA1"}));
		filters.add(FilterFactory::create("SNVs only", {"invert=yes"}));
		filters.add(FilterFactory::create("Allele frequency", {"max_af=0.123456789"}));
		filters.add(FilterFactory::create("Column match", {QString::fromUtf8("pattern=\xC3\xA4"), "column=gene"}));
		filters[1]->toggleEnabled();
		QByteArrayList serialized = filters.toText();
		S_EQUAL(serialized[0], "Genes\tgenes=TP53,BRCA1");
		S_EQUAL(serialized[1], "SNVs only\tinvert=yes\tdisabled");
		S_EQUAL(serialized[2], QByteArray("Allele frequency\tmax_af=") + QVariant(0.123456789).toByteArray());
		IS_TRUE(serialized[3].contains("pattern=\xC3\xA4"));
		FilterCascade restored = FilterCascade::fromText(serialized);
		IS_TRUE(filters == restored);
		IS_FALSE(restored[1]->enabled());
		restored[1]->toggleEnabled();
		IS_TRUE(filters == restored); //Enabled state is excluded from comparison.
		restored[0]->overrideConstraint("genes", "valid", "TP53,BRCA1");
		IS_TRUE(filters == restored); //Constraints are excluded from comparison.
		restored[0]->setStringList("genes", {"BRCA1", "TP53"});
		IS_FALSE(filters == restored);
	}

	TEST_METHOD(FilterResult_removeFlagged_BedpeFile)
	{
		BedpeFile svs;
		svs.append(BedpeLine("chr1", 10, 11, "chr1", 20, 21, StructuralVariantType::DEL, QByteArrayList()));
		svs.append(BedpeLine("chr2", 30, 31, "chr2", 40, 41, StructuralVariantType::DUP, QByteArrayList()));
		svs.append(BedpeLine("chr3", 50, 51, "chr3", 60, 61, StructuralVariantType::INV, QByteArrayList()));

		FilterResult result(3);
		result.flags()[0] = false;
		result.flags()[2] = false;
		result.removeFlagged(svs);

		I_EQUAL(svs.count(), 1);
		S_EQUAL(svs[0].chr1().strNormalized(true), "chr2");
		I_EQUAL(result.countPassing(), 1);
	}

	TEST_METHOD(FilterFactory_filterNames)
	{
		//all
		QStringList names = FilterFactory::filterNames();
		IS_TRUE(names.contains("Allele frequency"));
		IS_TRUE(names.contains("CNV size"));
		int count_all = names.count();

		//small variants
		names = FilterFactory::filterNames(VariantType::SNVS_INDELS);
		IS_TRUE(names.contains("Allele frequency"));
		IS_FALSE(names.contains("CNV size"));
		IS_TRUE(names.count()<count_all);

		//CNVs
		names = FilterFactory::filterNames(VariantType::CNVS);
		IS_FALSE(names.contains("Allele frequency"));
		IS_TRUE(names.contains("CNV size"));
		IS_TRUE(names.count()<count_all);
	}

	/********************************************* Filters for small variants *********************************************/

	TEST_METHOD(FilterRegion_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());
		FilterRegion filter;
		filter.setString("region", "chr1:62713224-62740449");
		filter.apply(vl, result);

		I_EQUAL(result.countPassing(), 12);
		IS_FALSE(result.flags()[0]);
		IS_FALSE(result.flags()[1]);
		IS_TRUE(result.flags()[2]);
		IS_TRUE(result.flags()[13]);
		IS_FALSE(result.flags()[14]);
	}

	TEST_METHOD(FilterAlleleFrequency_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());
		FilterAlleleFrequency filter;
		filter.setDouble("max_af", 1.0);
		filter.apply(vl, result);

		I_EQUAL(result.countPassing(), 22);
		IS_TRUE(result.flags()[70]);
		IS_TRUE(result.flags()[74]);
		IS_TRUE(result.flags()[101]);
		IS_TRUE(result.flags()[120]);
	}

	TEST_METHOD(FilterAlleleFrequency_apply_without_1000g)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_no1000g_in.GSvar"));

		FilterResult result(vl.count());
		FilterAlleleFrequency filter;
		filter.setDouble("max_af", 1.0);
		filter.apply(vl, result);

		I_EQUAL(result.countPassing(), 29);
		IS_TRUE(result.flags()[70]);
		IS_TRUE(result.flags()[74]);
		IS_TRUE(result.flags()[101]);
		IS_TRUE(result.flags()[120]);
	}

	TEST_METHOD(FilterSubpopulationAlleleFrequency_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());
		FilterSubpopulationAlleleFrequency filter;
		filter.setDouble("max_af", 1.0);
		filter.apply(vl, result);

		I_EQUAL(result.countPassing(), 9);
	}


	TEST_METHOD(FilterRegions_apply_specialCaseSingleRegion)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));
		I_EQUAL(vl.annotationIndexByName("filter"), 1);

		FilterResult result(vl.count());
		FilterRegions::apply(vl, BedFile("chr1", 27687465, 27687467), result);

		I_EQUAL(result.countPassing(), 1);
		IS_TRUE(result.flags()[0]);

		result.tagNonPassing(vl, "off-target", "Variants outside target region");
		I_EQUAL(vl.annotationIndexByName("filter"), 1);
		int filter_count = 0;
		for (int i=0; i<vl.count(); ++i)
		{
			if (vl[i].filters().contains("off-target"))
			{
				++filter_count;
			}
		}
		I_EQUAL(filter_count, 142);
	}

	TEST_METHOD(FilterRegions_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());
		BedFile regions;
		regions.append(BedLine("chr1", 62728830, 62728870));
		regions.append(BedLine("chr17", 41244430, 41245240));
		FilterRegions::apply(vl, regions, result);

		I_EQUAL(result.countPassing(), 5);
		IS_TRUE(result.flags()[5]);
		IS_TRUE(result.flags()[6]);
		IS_TRUE(result.flags()[134]);
		IS_TRUE(result.flags()[135]);
		IS_TRUE(result.flags()[136]);

		result.removeFlagged(vl);
		I_EQUAL(vl.count(), 5);
	}

	TEST_METHOD(FilterFilterColumnEmpty_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());
		FilterFilterColumnEmpty filter;
		filter.apply(vl, result);

		I_EQUAL(result.countPassing(), 109);
	}

	TEST_METHOD(FilterVariantIsSNP_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());
		FilterVariantIsSNV filter;
		filter.apply(vl, result);

		I_EQUAL(result.countPassing(), 135);
	}

	TEST_METHOD(FilterGenes_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//filter one gene
		FilterGenes filter;
		filter.setStringList("genes", QStringList() << "TP53");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 1);

		//filter two genes
		result.reset();
		filter.setStringList("genes", QStringList() << "TP53" << "BRCA1");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 8);

		//filter one gene (wildcard)
		result.reset();
		filter.setStringList("genes", QStringList() << "BRCA*");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 12);

		//filter one gene (wildcard with minus char)
		result.reset();
		filter.setStringList("genes", QStringList() << "*-*");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 8);

		//filter two genes (wildcard)
		result.reset();
		filter.setStringList("genes", QStringList() << "BRCA*" << "TP*");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 19);
	}

	TEST_METHOD(FilterVariantImpact_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//with one impact string
		FilterVariantImpact filter;
		filter.setStringList("impact", QStringList() << "HIGH");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);
		IS_TRUE(result.flags()[19]);
		IS_TRUE(result.flags()[47]);

		//with two impact strings
		result.reset();
		filter.setStringList("impact", QStringList() << "HIGH" << "MODERATE");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 60);
	}

	TEST_METHOD(FilterVariantCountNGSD_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//count 5
		FilterVariantCountNGSD filter;
		filter.setInteger("max_count", 5);
		filter.setBool("ignore_genotype", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 3);
		IS_TRUE(result.flags()[70]);
		IS_TRUE(result.flags()[92]);
		IS_TRUE(result.flags()[120]);

		//count 50
		result.reset();
		filter.setInteger("max_count", 50);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 9);

		//count 50 (ignore genotype)
		result.reset();
		filter.setBool("ignore_genotype", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 8);
	}

	TEST_METHOD(FilterClassificationNGSD_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//REMOVE
		FilterClassificationNGSD filter;
		filter.setString("action", "REMOVE");
		filter.setStringList("classes", QStringList() << "1" << "2");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 106);

		//FILTER
		result.reset(true);
		filter.setString("action", "FILTER");
		filter.setStringList("classes", QStringList() << "3" << "4" << "5");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 1);

		//KEEP
		result.reset(false);
		filter.setString("action", "KEEP");
		filter.setStringList("classes", QStringList() << "2" << "3");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 6);

	}

	TEST_METHOD(FilterFilterColumn_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//REMOVE
		FilterFilterColumn filter;
		filter.setString("action", "REMOVE");
		filter.setStringList("entries", QStringList() << "low_MQM");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 132);

		result.reset();
		filter.setString("action", "REMOVE");
		filter.setStringList("entries", QStringList() << "low_MQM" << "low_DP");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 125);

		//KEEP
		result.reset(false);
		filter.setString("action", "KEEP");
		filter.setStringList("entries", QStringList() << "low_DP");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 7);

		//FILTER
		result.reset();
		filter.setString("action", "FILTER");
		filter.setStringList("entries", QStringList() << "low_MQM");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 11);
	}

	TEST_METHOD(FilterGeneConstraint_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//gnomAD o/e
		FilterGeneConstraint filter;
		filter.setDouble("max_oe_lof", 0.1);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 1);
	}

	TEST_METHOD(FilterGeneInheritance_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		FilterGeneInheritance filter;
		filter.setStringList("modes", QStringList() << "AD");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 19);

		result.reset();
		filter.setStringList("modes", QStringList() << "AR");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 28);

		result.reset();
		filter.setStringList("modes", QStringList() << "AD" << "AR");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 44);
	}

	TEST_METHOD(FilterColumnMatchRegexp_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//REMOVE
		FilterColumnMatchRegexp filter;
		filter.setString("action", "REMOVE");
		filter.setString("column", "OMIM");
		filter.setString("pattern", "^$");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 108);

		//KEEP
		result.reset(false);
		filter.setString("action", "KEEP");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 35);

		//FILTER
		result.reset();
		filter.setString("action", "FILTER");
		filter.setString("column", "dbSNP");
		filter.setString("pattern", "^$");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 3);

	}

	TEST_METHOD(FilterGenotypeControl_apply_multiSample)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_multi.GSvar"));

		FilterResult result(vl.count());

		//hom
		FilterGenotypeControl filter;
		filter.setStringList("genotypes", QStringList() << "hom");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 103);

		//het
		result.reset();
		filter.setStringList("genotypes", QStringList() << "het");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 53);

		//wt/het (not hom)
		result.reset();
		filter.setStringList("genotypes", QStringList() << "wt" << "het");
		filter.setBool("same_genotype", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 153);

		//wt/het (not hom - same genotype)
		result.reset();
		filter.setStringList("genotypes", QStringList() << "wt" << "het");
		filter.setBool("same_genotype", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 152);
	}

	TEST_METHOD(FilterGenotypeAffected_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//hom
		FilterGenotypeAffected filter;
		filter.setStringList("genotypes", QStringList() << "hom");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 57);

		//het
		result.reset();
		filter.setStringList("genotypes", QStringList() << "het");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 86);
	}

	TEST_METHOD(FilterGenotypeAffected_apply_multiSample)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_multi.GSvar"));

		FilterResult result(vl.count());

		//hom
		FilterGenotypeAffected filter;
		filter.setStringList("genotypes", QStringList() << "hom");
		filter.setBool("same_genotype", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 65);

		//het
		result.reset();
		filter.setStringList("genotypes", QStringList() << "het");
		filter.setBool("same_genotype", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 95);

		//het
		result.reset();
		filter.setStringList("genotypes", QStringList() << "wt");
		filter.setBool("same_genotype", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 14);

		//wt/het (not hom)
		result.reset();
		filter.setStringList("genotypes", QStringList() << "wt" << "het");
		filter.setBool("same_genotype", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 109);
	}


	TEST_METHOD(FilterGenotypeAffected_apply_comphet)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//chr1 and high/moderate impact
		FilterRegions::apply(vl, BedFile("chr1", 1, 248956422), result);
		FilterVariantImpact filter2;
		filter2.setStringList("impact", QStringList() << "HIGH" << "MODERATE");
		filter2.apply(vl, result);
		I_EQUAL(result.countPassing(), 9);

		FilterGenotypeAffected filter3;
		filter3.setStringList("genotypes", QStringList() << "comp-het");
		filter3.apply(vl, result);
		I_EQUAL(result.countPassing(), 3);
	}

	TEST_METHOD(FilterGenotypeAffected_apply_comphet_hom)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//chr1 and high/moderate impact
		FilterRegions::apply(vl, BedFile("chr1", 1, 248956422), result);
		FilterVariantImpact filter2;
		filter2.setStringList("impact", QStringList() << "HIGH" << "MODERATE");
		filter2.apply(vl, result);
		I_EQUAL(result.countPassing(), 9);

		FilterGenotypeAffected filter3;
		filter3.setStringList("genotypes", QStringList() << "comp-het" << "hom");
		filter3.apply(vl, result);
		I_EQUAL(result.countPassing(), 6);
	}

	TEST_METHOD(FilterGenotypeAffected_apply_multiSample_comphet)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_multi.GSvar"));

		FilterResult result(vl.count());

		//low af variants
		FilterAlleleFrequency filter1;
		filter1.setDouble("max_af", 1.0);
		filter1.apply(vl, result);
		I_EQUAL(result.countPassing(), 39);

		FilterGenotypeAffected filter2;
		filter2.setStringList("genotypes", QStringList() << "comp-het");
		filter2.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);
	}

	TEST_METHOD(FilterGenotypeAffected_apply_multiSample_comphet_hom)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_multi.GSvar"));

		FilterResult result(vl.count());

		//low af variants
		FilterAlleleFrequency filter1;
		filter1.setDouble("max_af", 1.0);
		filter1.apply(vl, result);
		I_EQUAL(result.countPassing(), 39);

		FilterGenotypeAffected filter2;
		filter2.setStringList("genotypes", QStringList() << "comp-het" << "hom");
		filter2.apply(vl, result);
		I_EQUAL(result.countPassing(), 3);
	}

	TEST_METHOD(FilterGenotypeAffected_apply_comphet_phased)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_phased.GSvar"));

		FilterResult result(vl.count());

		//old method
		FilterGenotypeAffected filter1;
		filter1.setStringList("genotypes", QStringList() << "comp-het");
		filter1.apply(vl, result);
		I_EQUAL(result.countPassing(), 187);
		result.reset();

		//only phased
		FilterGenotypeAffected filter2;
		filter2.setStringList("genotypes", QStringList() << "comp-het (phased)");
		filter2.apply(vl, result);
		I_EQUAL(result.countPassing(), 68);
		result.reset();

		//only unphased
		FilterGenotypeAffected filter3;
		filter3.setStringList("genotypes", QStringList() << "comp-het (unphased)");
		filter3.apply(vl, result);
		I_EQUAL(result.countPassing(), 89);
		result.reset();

		//invalid input
		FilterGenotypeAffected filter4;
		filter4.setStringList("genotypes", QStringList() << "comp-het" << "comp-het (phased)");
		IS_THROWN(ArgumentException, filter4.apply(vl, result));
		filter4.setStringList("genotypes", QStringList() << "comp-het" << "comp-het (unphased)");
		IS_THROWN(ArgumentException, filter4.apply(vl, result));
		filter4.setStringList("genotypes", QStringList() << "comp-het (phased)" << "comp-het (unphased)");
		IS_THROWN(ArgumentException, filter4.apply(vl, result));
	}

	TEST_METHOD(FilterAnnotationPathogenic_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//FILTER
		FilterAnnotationPathogenic filter;
		filter.setStringList("sources", QStringList() << "HGMD" << "ClinVar");
		filter.setBool("also_likely_pathogenic", true);
		filter.setString("action", "FILTER");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 5);

		result.reset();
		filter.setStringList("sources", QStringList() << "HGMD" << "ClinVar");
		filter.setBool("also_likely_pathogenic", false);
		filter.setString("action", "FILTER");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);

		//KEEP
		result.reset(false);
		filter.setStringList("sources", QStringList() << "HGMD" << "ClinVar");
		filter.setBool("also_likely_pathogenic", true);
		filter.setString("action", "KEEP");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 5);

		result.reset(false);
		filter.setStringList("sources", QStringList() << "HGMD" << "ClinVar");
		filter.setBool("also_likely_pathogenic", false);
		filter.setString("action", "KEEP");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);

		result.reset(false);
		filter.setStringList("sources", QStringList() << "ClinVar");
		filter.setBool("also_likely_pathogenic", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 1);

		result.reset(false);
		filter.setStringList("sources", QStringList() << "ClinVar");
		filter.setBool("also_likely_pathogenic", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 1);

		result.reset(false);
		filter.setStringList("sources", QStringList() << "HGMD");
		filter.setBool("also_likely_pathogenic", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 4);

		result.reset(false);
		filter.setStringList("sources", QStringList() << "HGMD");
		filter.setBool("also_likely_pathogenic", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 1);
	}


	TEST_METHOD(FilterPredictionPathogenic_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//FILTER
		FilterPredictionPathogenic filter;
		filter.setString("action", "FILTER");
		filter.setInteger("min", 1);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 17);

		filter.setInteger("min", 2);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 0);

		//KEEP
		result.reset(false);
		filter.setString("action", "KEEP");
		filter.setInteger("min", 1);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 17);
	}

	TEST_METHOD(FilterAnnotationText_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//FILTER
		FilterAnnotationText filter;
		filter.setString("action", "FILTER");
		filter.setString("term", "bReast cancer");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 26);

		//KEEP
		result.reset(false);
		filter.setString("action", "KEEP");
		filter.setString("term", "ataXIA");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 4);

		//REMOVE
		result.reset();
		filter.setString("action", "REMOVE");
		filter.setString("term", "ataXIA");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 139);
	}

	TEST_METHOD(FilterVariantType_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default (HIGH:all MODERATE:all LOW:splice_region)
		FilterVariantType filter;
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 77);
	}

	TEST_METHOD(FilterVariantQC_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//no filter
		FilterVariantQC filter;
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 143);

		//qual
		result.reset();
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 200);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 138);

		//qual (apply to SNV)
		result.reset();
		filter.setString("apply_to", "SNV");
		filter.setInteger("qual", 200);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 139);

		//qual (apply to INDEL)
		result.reset();
		filter.setString("apply_to", "INDEL");
		filter.setInteger("qual", 200);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 142);

		//depth
		result.reset();
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 20);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 136);

		//GQ
		result.reset();
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 20);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 142);

		//min AF
		result.reset();
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0.3);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 133);

		//max AF
		result.reset();
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 0.3);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 10);

		//remove_special_calls
		result.reset();
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 142);
	}

	TEST_METHOD(FilterVariantQC_apply_multiSample)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_multi.GSvar"));

		FilterResult result(vl.count());

		//no filter
		FilterVariantQC filter;
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 256);

		//QUAL+depth
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 20);
		filter.setInteger("depth", 20);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 193);

		//GQ
		result.reset();
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 20);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 254);

		//remove_special_calls
		result.reset();
		filter.setString("apply_to", "all");
		filter.setInteger("qual", 0);
		filter.setInteger("depth", 0);
		filter.setInteger("min_gq", 0);
		filter.setDouble("min_af", 0);
		filter.setDouble("max_af", 1);
		filter.setBool("remove_special_calls", true);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 254);
	}

	TEST_METHOD(FilterTrio_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_trio.GSvar")); //pre-filtered: AF:1%, AF(sub):1%, NGSD count:20, QUAL:30, DP:10, MQM:30

		FilterResult result(vl.count());

		//default (all filters)
		FilterTrio filter;
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 17);

		//de-novo
		result.reset();
		filter.setStringList("types", QStringList() << "de-novo");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);

		//recessive
		result.reset();
		filter.setStringList("types", QStringList() << "recessive");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);

		//comp-het
		result.reset();
		filter.setStringList("types", QStringList() << "comp-het");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 4);

		//LOH
		result.reset();
		filter.setStringList("types", QStringList() << "LOH");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 3);

		//x-linked
		result.reset();
		filter.setStringList("types", QStringList() << "x-linked");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 6);

		//imprinting
		result.reset();
		filter.setStringList("types", QStringList() << "imprinting");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);
	}

	TEST_METHOD(FilterOMIM_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterOMIM filter;
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 108);
	}

	TEST_METHOD(FilterConservedness_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterConservedness filter;
		filter.setDouble("min_score", 2.0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 16);
	}

	TEST_METHOD(FilterRegulatory_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterRegulatory filter;
		filter.setString("action", "FILTER");
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);
	}

	TEST_METHOD(FilterSplice_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_newer_Annotation_in.GSvar"));

		FilterResult result(vl.count());


		FilterSpliceEffect filter;
		// MODUS FILTER:
		filter.setString("action", "FILTER");

		// all filters off
		filter.setString("MaxEntScan", "LOW");
		filter.setDouble("SpliceAi", 0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), result.flags().count());

		//only MES MODERATE
		result.reset();
		filter.setString("MaxEntScan", "MODERATE");
		filter.setDouble("SpliceAi", 0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);

		//only MES HIGH
		result.reset();
		filter.setString("MaxEntScan", "HIGH");
		filter.setDouble("SpliceAi", 0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 1);

		//only SpliceAi
		result.reset();
		filter.setString("MaxEntScan", "LOW");
		filter.setDouble("SpliceAi", 0.2);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 5);

		//combined
		result.reset();
		filter.setString("MaxEntScan", "MODERATE");
		filter.setDouble("SpliceAi", 0.4);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 3);

		// MODUS KEEP combined
		filter.setString("action", "KEEP");
		result.reset(false);
		filter.setString("MaxEntScan", "MODERATE");
		filter.setDouble("SpliceAi", 0.4);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 3);

		//only MES: increase
		result.reset(false);
		filter.setString("MaxEntScan", "MODERATE");
		filter.setDouble("SpliceAi", 0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 2);

		//only SpliceAi
		result.reset(false);
		filter.setString("MaxEntScan", "LOW");
		filter.setDouble("SpliceAi", 0.2);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 5);

		// all filters off:
		result.reset(false);
		filter.setString("MaxEntScan", "LOW");;
		filter.setDouble("SpliceAi", 0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 0);
	}

	TEST_METHOD(FilterVariantRNAAseAlleleFrequency_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantRNAAseAlleleFrequency filter;
		filter.setDouble("min_af", 0.33);
		filter.setDouble("max_af", 0.66);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 41);
	}

	TEST_METHOD(FilterVariantRNAAseAlt_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantRNAAseAlt filter;
		filter.setInteger("min_ac", 17);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 91);
	}

	TEST_METHOD(FilterVariantRNAAseDepth_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantRNAAseDepth filter;
		filter.setInteger("min_depth", 26);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 110);
	}

	TEST_METHOD(FilterVariantRNAAsePval_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantRNAAsePval filter;
		filter.setDouble("max_pval", 0.2);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 13);
	}

	TEST_METHOD(FilterVariantRNAAberrantSplicing_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantRNAAberrantSplicing filter;
		filter.setDouble("min_asf", 0.05);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 17);
	}

	TEST_METHOD(FilterVariantRNAExpressionFC_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantRNAExpressionFC filter;
		filter.setDouble("min_fc", 1.5);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 17);
	}

	TEST_METHOD(FilterVariantRNAExpressionZScore_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantRNAExpressionZScore filter;
		filter.setDouble("min_zscore", 1.25);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 22);
	}

	TEST_METHOD(FilterVariantRNAGeneExpression_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantRNAGeneExpression filter;
		filter.setDouble("min_tpm", 35);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 18);
	}

	TEST_METHOD(FilterVariantLrSrOverlap_apply)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterVariantLrSrOverlap filter;
		filter.setBool("invert", false);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 42);
	}


	/********************************************* Filters for small variants (somatic tumor-only) *********************************************/

	TEST_METHOD(FilterSomaticAlleleFrequency_apply_tumor_only)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_somatic_tumor_only.GSvar"));

		FilterResult result(vl.count());

		//default
		FilterSomaticAlleleFrequency filter;
		filter.setDouble("min_af_tum", 50.0);
		filter.setDouble("max_af_nor", 100.0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 6);

		//error if normal cutoff is set
		filter.setDouble("max_af_nor", 5.0);
		IS_THROWN(ArgumentException, filter.apply(vl, result));
	}

	/********************************************* Filters for small variants (somatic tumor-only) *********************************************/

	TEST_METHOD(FilterSomaticAlleleFrequency_apply_tumor_normal)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in_somatic_tumor_normal.GSvar"));

		FilterResult result(vl.count());

		//tumor
		FilterSomaticAlleleFrequency filter;
		filter.setDouble("min_af_tum", 15.0);
		filter.setDouble("max_af_nor", 100.0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 5);

		//error if normal cutoff is set
		filter.setDouble("max_af_nor", 2.0);
		filter.apply(vl, result);
		I_EQUAL(result.countPassing(), 4);
	}

	/********************************************* Filters for CNVs *********************************************/

	TEST_METHOD(FilterCnvSize_apply)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//FILTER action
		FilterCnvSize filter;
		filter.setDouble("size", 20.0);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 2);

		//KEEP action
		filter.setDouble("size", 17.0);
		filter.setString("action", "KEEP");
		result.reset(false);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 3);
	}

	TEST_METHOD(FilterCnvRegions_apply)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvRegions filter;
		filter.setInteger("regions", 4);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 1);
	}

	TEST_METHOD(FilterCnvCopyNumber_apply_ClinCNV_germline)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvCopyNumber filter;
		filter.setStringList("cn", QStringList() << "1");
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 37);
	}

	TEST_METHOD(FilterCnvAlleleFrequency_apply_ClinCNV_germline)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvAlleleFrequency filter;
		filter.setDouble("max_af", 0.02);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 6);
	}

	TEST_METHOD(FilterCnvLoglikelihood_apply)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvLoglikelihood filter;
		filter.setDouble("min_ll", 11.0);
		filter.setBool("scale_by_regions", false);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 2);
	}

	TEST_METHOD(FilterCnvLoglikelihood_apply_scaled)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvLoglikelihood filter;
		filter.setDouble("min_ll", 7.0);
		filter.setBool("scale_by_regions", true);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 7);
	}

	TEST_METHOD(FilterCnvLoglikelihood_apply_multi)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline_multi.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvLoglikelihood filter;
		filter.setDouble("min_ll", 200.0);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 7);
	}

	TEST_METHOD(FilterCnvLoglikelihood_apply_trio_with_regions)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline_trio_with_regions.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvLoglikelihood filter;
		filter.setDouble("min_ll", 20.0);
		filter.setBool("scale_by_regions", true);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 7);
	}

	TEST_METHOD(FilterCnvQvalue_apply)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvQvalue filter;
		filter.setDouble("max_q", 0.0001);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 2);
	}

	TEST_METHOD(FilterCnvQvalue_apply_multi)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline_multi.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvQvalue filter;
		filter.setDouble("max_q", 0.0);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 20);
	}

	TEST_METHOD(FilterCnvCompHet_apply_cnv_snvindel)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvCompHet filter;
		filter.setString("mode", "CNV-SNV/INDEL");
		filter.setHetHitGenes(GeneSet() << "SKI" << "PER3" << "BRCA1" << "BRCA2" << "TP53");
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 2);
	}

	TEST_METHOD(FilterCnvOMIM_apply)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		//default
		FilterCnvOMIM filter;
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 20);
	}


	TEST_METHOD(FilterCnvCnpOverlap_apply)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterResult result(cnvs.count());

		FilterCnvCnpOverlap filter;
		filter.setDouble("max_ol", 0.001);
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 65);
	}

	TEST_METHOD(FilterCnvPathogenicCnvOverlap_apply_filter)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_somatic.tsv"));

		FilterResult result(cnvs.count());

		FilterCnvPathogenicCnvOverlap filter;
		filter.apply(cnvs, result);
		I_EQUAL(result.countPassing(), 3);
	}


	TEST_METHOD(FilterCnvPathogenicCnvOverlap_apply_keep)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_somatic.tsv"));

		FilterResult result(cnvs.count(), false);

		FilterCnvPathogenicCnvOverlap filter;
		filter.setString("action", "KEEP");
		filter.apply(cnvs, result);

		I_EQUAL(result.countPassing(), 3);
	}
	/********************************************* Default filters for CNVs *********************************************/

	TEST_METHOD(default_filters_ClinCNV_germline_single)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline.tsv"));

		FilterCascade filters = FilterCascadeFile::load(TESTDATA("data_in/CnvList_filters.ini"), "default filter (ClinCNV)");
		FilterResult result = filters.apply(cnvs, true);
		I_EQUAL(result.countPassing(), 0);
	}

	TEST_METHOD(default_filters_ClinCNV_germline_multi)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_germline_trio_with_regions.tsv"));

		FilterCascade filters = FilterCascadeFile::load(TESTDATA("data_in/CnvList_filters.ini"), "default filter (ClinCNV)");
		FilterResult result = filters.apply(cnvs, true);
		I_EQUAL(result.countPassing(), 116);
	}

	TEST_METHOD(default_filters_ClinCNV_somatic)
	{
		CnvList cnvs;
		cnvs.load(TESTDATA("data_in/CnvList_ClinCNV_somatic.tsv"));

		FilterCascade filters = FilterCascadeFile::load(TESTDATA("data_in/CnvList_filters.ini"), "default filter (ClinCNV)");
		FilterResult result = filters.apply(cnvs, false);
		I_EQUAL(result.countPassing(), 31);
	}


	/********************************************* Filters for SVs *********************************************/

	TEST_METHOD(FilterSvType_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvType filter;
		filter.setStringList("Structural variant type", QStringList("DEL"));
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 29);
	}

	TEST_METHOD(FilterSvRemoveChromosomeType_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		//default
		FilterSvRemoveChromosomeType filter;
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 74);
	}

	TEST_METHOD(FilterSvGenotypeAffected_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvGenotypeAffected filter;
		filter.setStringList("genotypes", QStringList("hom"));
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 43);
	}

	TEST_METHOD(FilterSvGenotypeAffected_apply_multi)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline_multi.bedpe"));

		FilterResult result(svs.count());

		FilterSvGenotypeAffected filter;
		filter.setStringList("genotypes", QStringList("hom"));
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 6);
	}

	TEST_METHOD(FilterSvGenotypeControl_apply_multi)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline_multi.bedpe"));

		FilterResult result(svs.count());

		FilterSvGenotypeControl filter;
		filter.setStringList("genotypes", QStringList() << "het" << "wt");
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 10);
	}

	TEST_METHOD(FilterSvQuality_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvQuality filter;
		filter.setInteger("quality", 365);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 72);
	}

	TEST_METHOD(FilterSvFilterColumn_remove)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvFilterColumn filter;
		filter.setStringList("entries", QStringList("AMBIGUOUS"));
		filter.setString("action", "REMOVE");
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 74);
	}

	TEST_METHOD(FilterSvFilterColumn_filter)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvFilterColumn filter;
		filter.setStringList("entries", QStringList("MaxDepth"));
		filter.setString("action", "FILTER");
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 2);
	}

    TEST_METHOD(FilterSvFilterColumn_filterMulti)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvFilterColumn filter;
		filter.setStringList("entries", QStringList() << "MaxDepth" << "SampleFT");
		filter.setString("action", "FILTER");
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 7);
	}

	TEST_METHOD(FilterSvFilterColumn_keep)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		//pre-filter SVs
		FilterSvType pre_filter;
		pre_filter.setStringList("Structural variant type", QStringList("DEL"));
		pre_filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 29);


		FilterSvFilterColumn filter;
		filter.setStringList("entries", QStringList("AMBIGUOUS"));
		filter.setString("action", "KEEP");
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 42);
	}

	TEST_METHOD(FilterSvPairedReadAF_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvPairedReadAF filter;
		filter.setDouble("Paired Read AF", 0.4);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 8);
	}

	TEST_METHOD(FilterSvPairedReadAF_apply_multi)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline_multi.bedpe"));

		FilterResult result(svs.count());

		FilterSvPairedReadAF filter;
		filter.setDouble("Paired Read AF", 0.13);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 2);
	}

    TEST_METHOD(FilterSvPairedReadAF_apply_multi2)
    {
        BedpeFile svs;
        svs.load(TESTDATA("data_in/SV_Manta_germline_multi.bedpe"));

        FilterResult result(svs.count());

        FilterSvPairedReadAF filter;
        filter.setDouble("Paired Read AF", 0.13);
        filter.setBool("only_affected", true);
        filter.apply(svs, result);
        I_EQUAL(result.countPassing(), 2);
    }

	TEST_METHOD(FilterSvSplitReadAF_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvSplitReadAF filter;
		filter.setDouble("Split Read AF", 0.2);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 11);
	}

	TEST_METHOD(FilterSvSplitReadAF_apply_multi)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline_multi.bedpe"));

		FilterResult result(svs.count());

		FilterSvSplitReadAF filter;
		filter.setDouble("Split Read AF", 0.55);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 2);
	}

    TEST_METHOD(FilterSvSplitReadAF_apply_multi2)
    {
        BedpeFile svs;
        svs.load(TESTDATA("data_in/SV_Manta_germline_multi.bedpe"));

        FilterResult result(svs.count());

        FilterSvSplitReadAF filter;
		filter.setDouble("Split Read AF", 0.55);
        filter.setBool("only_affected", true);
        filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 4);
    }

	TEST_METHOD(FilterSvPeReadDepth_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvPeReadDepth filter;
		filter.setInteger("PE Read Depth", 10);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 35);
	}

	TEST_METHOD(FilterSvPeReadDepth_apply_multi)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline_multi.bedpe"));

		FilterResult result(svs.count());

		FilterSvPeReadDepth filter;
		filter.setInteger("PE Read Depth", 20);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 2);
	}

    TEST_METHOD(FilterSvPeReadDepth_apply_multi2)
    {
        BedpeFile svs;
        svs.load(TESTDATA("data_in/SV_Manta_germline_multi.bedpe"));

        FilterResult result(svs.count());

        FilterSvPeReadDepth filter;
        filter.setInteger("PE Read Depth", 20);
        filter.setBool("only_affected", true);
        filter.apply(svs, result);
        I_EQUAL(result.countPassing(), 3);
    }

	TEST_METHOD(FilterSvSomaticscore_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_somatic.bedpe"));

		FilterResult result(svs.count());

		FilterSvSomaticscore filter;
		filter.setInteger("Somaticscore", 60);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 4);
	}

	TEST_METHOD(FilterSvGeneConstraint_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// default
		FilterSvGeneConstraint filter;
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 21l);
	}

	TEST_METHOD(FilterSvSize_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvSize filter;
		filter.setInteger("min_size", 100);
		filter.setInteger("max_size", 600);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 33);
	}

	TEST_METHOD(FilterSvOMIM_filter_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// default
		FilterSvOMIM filter;
		filter.setString("action", "FILTER");
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 12);
	}

	TEST_METHOD(FilterSvOMIM_remove_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// default
		FilterSvOMIM filter;
		filter.setString("action", "REMOVE");
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 75);
	}

	TEST_METHOD(FilterSvCountNGSD_apply_default)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// default
		FilterSvCountNGSD filter1;
		filter1.apply(svs, result);
		I_EQUAL(result.countPassing(), 84);
	}

	TEST_METHOD(FilterSvCountNGSD_apply_ignore_genotype)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// overlap
		FilterSvCountNGSD filter;
		filter.setBool("ignore_genotype", true);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 76);

	}

	TEST_METHOD(FilterSvCountNGSD_apply_custom)
	{

		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// custom maximum
		FilterSvCountNGSD filter;
		filter.setInteger("max_count", 10);
		filter.setBool("ignore_genotype", true);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 71);
	}

	TEST_METHOD(FilterSvAfNGSD_apply_default)
	{

		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// default maximum
		FilterSvAfNGSD filter;
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 78);
	}

	TEST_METHOD(FilterSvAfNGSD_apply_custom)
	{

		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// custom maximum
		FilterSvAfNGSD filter;
		filter.setDouble("max_af", 50.0);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 83);
	}

	TEST_METHOD(FilterSvBreakpointDensityNGSD_default)
	{

		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// default maximum
		FilterSvBreakpointDensityNGSD filter;
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 85);
	}

	TEST_METHOD(FilterSvBreakpointDensityNGSD_custom)
	{

		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// custom maximum
		FilterSvBreakpointDensityNGSD filter;
		filter.setInteger("max_density", 4);
		filter.setBool("remove_strict", true);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 82);
	}

	TEST_METHOD(FilterSvBreakpointDensityNGSD_system_specific)
	{

		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		// custom maximum
		FilterSvBreakpointDensityNGSD filter;
		filter.setInteger("max_density", 1);
		filter.setBool("only_system_specific", true);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 84);
	}

	TEST_METHOD(FilterSvTrio_apply)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline_trio.bedpe"));

		FilterResult result(svs.count());

		// custom maximum
		FilterSvTrio filter;
		filter.setString("gender_child", "female");
		// de-novo
		filter.setStringList("types", QStringList() << "de-novo");
		result.reset();
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 10);
		// recessive
		filter.setStringList("types", QStringList() << "recessive");
		result.reset();
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 10);
		// imprinting
		filter.setStringList("types", QStringList() << "imprinting");
		result.reset();
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 5);
	}

	TEST_METHOD(FilterSvPathogenic_apply_filter)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvPathogenic filter;
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 1);
	}

	TEST_METHOD(FilterSvPathogenic_apply_keep)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterResult result(svs.count(), false);

		FilterSvPathogenic filter;
		filter.setString("action", "KEEP");
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 1);
	}

	/********************************************* Filters for lrSVs *********************************************/

	TEST_METHOD(FilterSvLrAF_apply)
	{

		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Sniffles_germline.bedpe"));

		FilterResult result(svs.count());

		FilterSvLrAF filter;
		filter.setDouble("min_af", 0.2);
		filter.setDouble("max_af", 0.4);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 15);
	}

	TEST_METHOD(FilterSvLrSupportReads_apply)
	{

		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Sniffles_germline.bedpe"));

		FilterResult result(svs.count());

		// custom maximum
		FilterSvLrSupportReads filter;
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 73);

		filter.setInteger("min_support", 15);
		filter.apply(svs, result);
		I_EQUAL(result.countPassing(), 32);
	}


	/********************************************* Default filters for SVs *********************************************/

	TEST_METHOD(default_filters_SV_germline)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_germline.bedpe"));

		FilterCascade filters = FilterCascadeFile::load(TESTDATA("data_in/SV_filters.ini"), "germline");
		FilterResult result = filters.apply(svs, true);
		I_EQUAL(result.countPassing(), 74);
	}

	TEST_METHOD(default_filters_SV_somatic)
	{
		BedpeFile svs;
		svs.load(TESTDATA("data_in/SV_Manta_somatic.bedpe"));

		FilterCascade filters = FilterCascadeFile::load(TESTDATA("data_in/SV_filters.ini"), "somatic");
		FilterResult result = filters.apply(svs, true);
		I_EQUAL(result.countPassing(), 8);
	}


	/********************************************* store/load all filters *********************************************/

	TEST_METHOD(store_and_load)
	{
		QString tmp_file = Helper::tempFileName(".txt");
		QStringList names = FilterFactory::filterNames();
		foreach(QString name, names)
		{
			//store
			FilterCascade filter_cascade;
			filter_cascade.add(FilterFactory::create(name));
			filter_cascade.store(tmp_file);

			//load
			FilterCascade filter_cascade2;
			filter_cascade2.load(tmp_file);

			//compare
			IS_TRUE(filter_cascade==filter_cascade2);
		}
	}

	TEST_METHOD(load_bug_empty_enum)
	{
		VariantList vl;
		vl.load(TESTDATA("data_in/VariantFilter_in.GSvar"));

		FilterCascade filter;
		filter.load(TESTDATA("data_in/FilterCascade_bug_empty_enum.txt"));
		filter.apply(vl, true);
	}

};
