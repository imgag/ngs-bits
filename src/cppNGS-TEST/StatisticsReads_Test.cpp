#include "TestFrameworkNGS.h"
#include "StatisticsReads.h"
#include "BamWriter.h"

TEST_CLASS(StatisticsReads_Test)
{
private:

	void compareResults(const QCCollection& actual, const QCCollection& expected)
	{
		I_EQUAL(actual.count(), expected.count());
		for (int i=0; i<actual.count(); ++i)
		{
			S_EQUAL(actual[i].accession(), expected[i].accession());
			if (actual[i].type()==QCValueType::IMAGE)
			{
				IS_TRUE(actual[i].asImage()==expected[i].asImage());
			}
			else
			{
				S_EQUAL(actual[i].toString(10), expected[i].toString(10));
			}
		}
	}

	TEST_METHOD(parallel_bam)
	{
		for (const QByteArray& filename : {TESTDATA("data_in/panel.bam"), TESTDATA("data_in/Statistics_longread.bam")})
		{
			for (bool single_end : {false, true})
			{
				//The panel covers repeated batch reuse, the long reads cover variable lengths and partial batches.
				if (filename.endsWith("Statistics_longread.bam") && !single_end) continue;
				QCCollection expected = StatisticsReads::fromBam(filename, "", single_end, 1).getResult();
				for (int threads : {2, 4})
				{
					compareResults(StatisticsReads::fromBam(filename, "", single_end, threads).getResult(), expected);
				}
			}
		}
	}

	TEST_METHOD(parallel_cram)
	{
		SKIP_IF_NO_HG38_GENOME();
		QString reference = Settings::string("reference_genome", true);
		QCCollection expected = StatisticsReads::fromBam(TESTDATA("data_in/cramTest.cram"), reference, false, 1).getResult();
		compareResults(StatisticsReads::fromBam(TESTDATA("data_in/cramTest.cram"), reference, false, 4).getResult(), expected);
	}

	TEST_METHOD(parallel_errors)
	{
		IS_THROWN(ArgumentException, StatisticsReads::fromBam("", "", false, 0));
		IS_THROWN(ArgumentException, StatisticsReads::fromBam("", "", false, -1));
		IS_THROWN(FileAccessException, StatisticsReads::fromBam("out/StatisticsReads_missing.bam", "", false, 4));
		BamReader reader(TESTDATA("data_in/panel.bam"));
		BamAlignment al;
		IS_TRUE(reader.getNextAlignment(al));
		QByteArray qualities = al.qualities();
		{
			BamWriter writer("out/StatisticsReads_invalid_quality.bam");
			writer.writeHeader(reader);
			al.setQualities(QByteArray(al.length(), static_cast<char>(33+100)));
			writer.writeAlignment(al);
			al.setQualities(qualities);
			//Enough records to reuse a batch after its worker has failed.
			for (int i=0; i<100000; ++i) writer.writeAlignment(al);
		}
		IS_THROWN(ArgumentException, StatisticsReads::fromBam("out/StatisticsReads_invalid_quality.bam", "", false, 2));
		{
			BamWriter writer("out/StatisticsReads_invalid_last_batch.bam");
			writer.writeHeader(reader);
			al.setQualities(QByteArray(al.length(), static_cast<char>(33+100)));
			writer.writeAlignment(al);
		}
		//A failure in the last, partial batch must also reach the caller.
		IS_THROWN(ArgumentException, StatisticsReads::fromBam("out/StatisticsReads_invalid_last_batch.bam", "", false, 4));
	}

	TEST_METHOD(reads)
	{
		StatisticsReads stats;

		FastqEntry e;
		FastqFileStream stream(TESTDATA("data_in/example6.fastq.gz"), false);
		while(!stream.atEnd())
		{
			stream.readEntry(e);
			stats.update(e, StatisticsReads::FORWARD);
		}
		FastqFileStream stream2(TESTDATA("data_in/example7.fastq.gz"), false);
		while(!stream2.atEnd())
		{
			stream2.readEntry(e);
			stats.update(e, StatisticsReads::REVERSE);
		}

		QCCollection result = stats.getResult();
		S_EQUAL(result[0].name(), QString("read count"));
		S_EQUAL(result[0].toString(), QString("5000"));
		S_EQUAL(result[1].name(), QString("read length"));
		S_EQUAL(result[1].toString(), QString("151"));
        S_EQUAL(result[2].name(), QString("bases sequenced (MB)"));
        S_EQUAL(result[2].toString(), QString("0.76"));
        S_EQUAL(result[3].name(), QString("Q20 read percentage"));
        S_EQUAL(result[3].toString(), QString("99.40"));
		S_EQUAL(result[4].name(), QString("Q20 base percentage"));
		S_EQUAL(result[4].toString(), QString("96.77"));
		S_EQUAL(result[5].name(), QString("Q30 base percentage"));
		S_EQUAL(result[5].toString(), QString("96.30"));
		S_EQUAL(result[6].name(), QString("no base call percentage"));
		S_EQUAL(result[6].toString(), QString("0.00"));
		S_EQUAL(result[7].name(), QString("gc content percentage"));
		S_EQUAL(result[7].toString(), QString("46.26"));
		S_EQUAL(result[8].name(), QString("base distribution plot"));
		IS_TRUE(result[8].type()==QCValueType::IMAGE);
		S_EQUAL(result[9].name(), QString("Q score plot"));
		IS_TRUE(result[9].type()==QCValueType::IMAGE);
		S_EQUAL(result[10].name(), QString("read Q score distribution"));
		IS_TRUE(result[10].type()==QCValueType::IMAGE);
		I_EQUAL(result.count(), 11);

		//check that there is a description for each term
		for (int i=0; i<result.count(); ++i)
		{
			IS_TRUE(result[i].description()!="");
		}
	}
};
