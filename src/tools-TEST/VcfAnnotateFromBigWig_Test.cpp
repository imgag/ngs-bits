#include "TestFramework.h"
#include "TestFrameworkNGS.h"
#include "Helper.h"
#include <QProcess>

TEST_CLASS(VcfAnnotateFromBigWig_Test)
{
private:
	TEST_METHOD(worker_failures)
	{
		const QString input = Helper::tempFileName(".vcf");
		Helper::storeTextFile(input, {"chr1\tinvalid\t.\tA\tG\t.\t.\t."});

		const QList<QPair<QString, QByteArray>> failures = {
			{TESTDATA("data_in/VcfAnnotateFromBigWig_phyloP_chr1_part.bw"), "Could not convert VCF variant position 'invalid'"},
			{TESTDATA("data_in/VcfAnnotateFromBigWig_in.vcf"), "Magic number of file doesn't belong to BigWig"}
		};
		for (const auto& [bw, message] : failures)
		{
			QProcess process;
			process.start(QCoreApplication::applicationDirPath() + "/VcfAnnotateFromBigWig", {"-mode", "max", "-threads", "3", "-prefetch", "3", "-block_size", "1", "-name", "PHYLOP", "-in", input, "-bw", bw});
			IS_TRUE(process.waitForFinished());
			I_EQUAL(process.exitStatus(), QProcess::NormalExit);
			I_EQUAL(process.exitCode(), 1);
			const QByteArray error = process.readAllStandardError();
			if (!error.contains(message)) TEST_FAILED("Expected '" + message + "' in stderr:\n" + error);
		}
	}

	TEST_METHOD(small_bounded_queue)
	{
		const QStringList modes = {"max", "min", "avg", "none"};
		for (int i = 0; i < modes.size(); ++i)
		{
			EXECUTE("VcfAnnotateFromBigWig", "-mode " + modes[i] + " -threads 3 -prefetch 3 -block_size 1 -in " + TESTDATA("data_in/VcfAnnotateFromBigWig_in2.vcf") + " -out out/VcfAnnotateFromBigWig_bounded.vcf -name PHYLOP -bw " + TESTDATA("data_in/VcfAnnotateFromBigWig_phyloP_chr1_part.bw"));
			COMPARE_FILES("out/VcfAnnotateFromBigWig_bounded.vcf", TESTDATA("data_out/VcfAnnotateFromBigWig_out" + QByteArray::number(i + 2) + ".vcf"));
		}
	}

	TEST_METHOD(test01)
	{
		EXECUTE("VcfAnnotateFromBigWig", "-mode max -in " + TESTDATA("data_in/VcfAnnotateFromBigWig_in.vcf") + " -out out/VcfAnnotateFromBigWig_out1.vcf -name PHYLOP -bw " + TESTDATA("data_in/VcfAnnotateFromBigWig_phyloP_chr1_part.bw"));
		VCF_IS_VALID("out/VcfAnnotateFromBigWig_out1.vcf");
		COMPARE_FILES("out/VcfAnnotateFromBigWig_out1.vcf", TESTDATA("data_out/VcfAnnotateFromBigWig_out1.vcf"))
	}

	TEST_METHOD(test01_multithreaded)
	{
		EXECUTE("VcfAnnotateFromBigWig", "-mode max -threads 5 -block_size 25 -in " + TESTDATA("data_in/VcfAnnotateFromBigWig_in.vcf") + " -out out/VcfAnnotateFromBigWig_out1.vcf -name PHYLOP -bw " + TESTDATA("data_in/VcfAnnotateFromBigWig_phyloP_chr1_part.bw"));
		VCF_IS_VALID("out/VcfAnnotateFromBigWig_out1.vcf");
		COMPARE_FILES("out/VcfAnnotateFromBigWig_out1.vcf", TESTDATA("data_out/VcfAnnotateFromBigWig_out1.vcf"))
	}

	TEST_METHOD(mode_max)
	{
		EXECUTE("VcfAnnotateFromBigWig", "-mode max -in " + TESTDATA("data_in/VcfAnnotateFromBigWig_in2.vcf") + " -out out/VcfAnnotateFromBigWig_out2.vcf -name PHYLOP -bw " + TESTDATA("data_in/VcfAnnotateFromBigWig_phyloP_chr1_part.bw"));
		VCF_IS_VALID("out/VcfAnnotateFromBigWig_out2.vcf");
		COMPARE_FILES("out/VcfAnnotateFromBigWig_out2.vcf", TESTDATA("data_out/VcfAnnotateFromBigWig_out2.vcf"))
	}

	TEST_METHOD(mode_min)
	{
		EXECUTE("VcfAnnotateFromBigWig", "-mode min -in " + TESTDATA("data_in/VcfAnnotateFromBigWig_in2.vcf") + " -out out/VcfAnnotateFromBigWig_out3.vcf -name PHYLOP -bw " + TESTDATA("data_in/VcfAnnotateFromBigWig_phyloP_chr1_part.bw"));
		VCF_IS_VALID("out/VcfAnnotateFromBigWig_out2.vcf");
		COMPARE_FILES("out/VcfAnnotateFromBigWig_out3.vcf", TESTDATA("data_out/VcfAnnotateFromBigWig_out3.vcf"))
	}

	TEST_METHOD(mode_avg)
	{
		EXECUTE("VcfAnnotateFromBigWig", "-mode avg -in " + TESTDATA("data_in/VcfAnnotateFromBigWig_in2.vcf") + " -out out/VcfAnnotateFromBigWig_out4.vcf -name PHYLOP -bw " + TESTDATA("data_in/VcfAnnotateFromBigWig_phyloP_chr1_part.bw"));
		VCF_IS_VALID("out/VcfAnnotateFromBigWig_out2.vcf");
		COMPARE_FILES("out/VcfAnnotateFromBigWig_out4.vcf", TESTDATA("data_out/VcfAnnotateFromBigWig_out4.vcf"))
	}

	TEST_METHOD(mode_none)
	{
		EXECUTE("VcfAnnotateFromBigWig", "-mode none -in " + TESTDATA("data_in/VcfAnnotateFromBigWig_in2.vcf") + " -out out/VcfAnnotateFromBigWig_out5.vcf -name PHYLOP -bw " + TESTDATA("data_in/VcfAnnotateFromBigWig_phyloP_chr1_part.bw"));
		VCF_IS_VALID("out/VcfAnnotateFromBigWig_out2.vcf");
		COMPARE_FILES("out/VcfAnnotateFromBigWig_out5.vcf", TESTDATA("data_out/VcfAnnotateFromBigWig_out5.vcf"))
	}
};
