#include "TestFrameworkNGS.h"
#include "Settings.h"

TEST_CLASS(BamHaplotag_Test)
{
private:

	//default parameters: reads with HP/PS tags of a previous run are re-tagged, phased SNV converted to '0/1' gets its original phase, non-PASS variant, phased variant without PS, multi-allelic and haploid variants stay unchanged.
	//Second pass: 9 reads that only cover the unphased indel at chr20:5491021 are tagged with it after it was phased.
	TEST_METHOD(default_parameters)
	{
		SKIP_IF_NO_HG38_GENOME();

		QString ref_file = Settings::string("reference_genome", true);
		EXECUTE("BamHaplotag", "-in " + TESTDATA("data_in/BamHaplotag_in1.bam") + " -vcf " + TESTDATA("data_in/BamHaplotag_in1.vcf") + " -out out/BamHaplotag_out1.bam -out_vcf out/BamHaplotag_out1.vcf -ref " + ref_file);
		COMPARE_FILES("out/BamHaplotag_out1.vcf", TESTDATA("data_out/BamHaplotag_out1.vcf"));
		BAM_TO_TEXT("out/BamHaplotag_out1.bam", "out/BamHaplotag_out1.bam.txt");
		BAM_TO_TEXT(TESTDATA("data_out/BamHaplotag_out1.bam"), "out/BamHaplotag_out1.expected.txt");
		COMPARE_FILES("out/BamHaplotag_out1.bam.txt", "out/BamHaplotag_out1.expected.txt");
	}

	//strict thresholds, one pass: only one variant has enough votes
	TEST_METHOD(strict_thresholds_multithreaded)
	{
		SKIP_IF_NO_HG38_GENOME();

		QString ref_file = Settings::string("reference_genome", true);
		EXECUTE("BamHaplotag", "-in " + TESTDATA("data_in/BamHaplotag_in1.bam") + " -vcf " + TESTDATA("data_in/BamHaplotag_in1.vcf") + " -out out/BamHaplotag_out2.bam -out_vcf out/BamHaplotag_out2.vcf -ref " + ref_file + " -var_min_reads 55 -var_min_frac 0.9 -read_min_frac 0.9 -window 5 -tag_supplementary -threads 4 -single_pass");
		COMPARE_FILES("out/BamHaplotag_out2.vcf", TESTDATA("data_out/BamHaplotag_out2.vcf"));
		BAM_TO_TEXT("out/BamHaplotag_out2.bam", "out/BamHaplotag_out2.bam.txt");
		BAM_TO_TEXT(TESTDATA("data_out/BamHaplotag_out2.bam"), "out/BamHaplotag_out2.expected.txt");
		COMPARE_FILES("out/BamHaplotag_out2.bam.txt", "out/BamHaplotag_out2.expected.txt");
	}

	//multi-allelic variant: HG002 ONT, unphased multi-allelic heterozygous insertion '2/1' at chr20:734610 is phased as '1|2' (as in GIAB v5.0q), unphased indel at chr20:733573 as '1|0'
	TEST_METHOD(multi_allelic)
	{
		SKIP_IF_NO_HG38_GENOME();

		QString ref_file = Settings::string("reference_genome", true);
		EXECUTE("BamHaplotag", "-in " + TESTDATA("data_in/BamHaplotag_in2.bam") + " -vcf " + TESTDATA("data_in/BamHaplotag_in2.vcf") + " -out out/BamHaplotag_out3.bam -out_vcf out/BamHaplotag_out3.vcf -ref " + ref_file);
		COMPARE_FILES("out/BamHaplotag_out3.vcf", TESTDATA("data_out/BamHaplotag_out3.vcf"));
		BAM_TO_TEXT("out/BamHaplotag_out3.bam", "out/BamHaplotag_out3.bam.txt");
		BAM_TO_TEXT(TESTDATA("data_out/BamHaplotag_out3.bam"), "out/BamHaplotag_out3.expected.txt");
		COMPARE_FILES("out/BamHaplotag_out3.bam.txt", "out/BamHaplotag_out3.expected.txt");
	}
};
