#include "TestFramework.h"
#include "VcfFile.h"

namespace
{
// Validate the output independently of the tool, including Number=G without
// requiring a reference genome. Golden files additionally verify value order.
void checkValue(const QByteArray& value, const InfoFormatLine& def, int alleles, int ploidy)
{
	IS_TRUE(!value.isEmpty());
	if (value==".") return;
	QByteArrayList values = value.split(',');
	if (def.number=="G")
	{
		qint64 count = 1;
		int p = 0;
		do
		{
			++p;
			count = count*(alleles+p-1)/p;
		}
		while (count<values.size() && (ploidy==0 || p<ploidy));
		I_EQUAL(count, values.size());
		if (ploidy!=0) I_EQUAL(p, ploidy);
	}
	else if (def.number!=".")
	{
		int count = def.number=="A" ? alleles-1 : def.number=="R" ? alleles : def.number.toInt();
		I_EQUAL(values.size(), count);
	}
	for (const QByteArray& item : values)
	{
		IS_TRUE(!item.isEmpty());
		if (item==".") continue;
		bool ok = true;
		if (def.type=="Integer") item.toInt(&ok);
		else if (def.type=="Float") item.toDouble(&ok);
		else if (def.type=="Character") ok = item.size()==1;
		IS_TRUE(ok);
	}
}

void checkAnnotations(const QString& path)
{
	QFile file(path);
	IS_TRUE(file.open(QIODevice::ReadOnly));
	QHash<QByteArray, InfoFormatLine> info, format;
	int columns = 0;
	while (!file.atEnd())
	{
		QByteArray line = file.readLine().trimmed();
		if (line.startsWith("##INFO=<") || line.startsWith("##FORMAT=<"))
		{
			VcfHeader header;
			bool is_info = line.startsWith("##INFO=<");
			if (is_info) header.setInfoLine(line, 0);
			else header.setFormatLine(line, 0);
			InfoFormatLine def = is_info ? header.infoLines().last() : header.formatLines().last();
			auto& definitions = is_info ? info : format;
			IS_TRUE(!definitions.contains(def.id));
			definitions.insert(def.id, def);
		}
		if (line.startsWith("#CHROM")) columns = line.split('\t').size();
		if (line.startsWith('#')) continue;
		QByteArrayList fields = line.split('\t');
		I_EQUAL(fields.size(), columns);
		IS_TRUE(columns==8 || columns>=10);
		int alleles = fields[4].split(',').size()+1;
		QSet<QByteArray> keys;
		for (const QByteArray& entry : fields[7].split(';'))
		{
			if (entry==".") continue;
			int eq = entry.indexOf('=');
			QByteArray key = eq<0 ? entry : entry.left(eq);
			IS_TRUE(info.contains(key));
			IS_TRUE(!keys.contains(key));
			keys.insert(key);
			if (info[key].type=="Flag")
			{
				I_EQUAL(eq, -1);
				S_EQUAL(info[key].number, "0");
			}
			else
			{
				IS_TRUE(eq>0);
				checkValue(entry.mid(eq+1), info[key], alleles, 0);
			}
		}
		if (columns==8) continue;
		QByteArrayList names = fields[8].split(':');
		keys.clear();
		for (const QByteArray& name : names)
		{
			IS_TRUE(format.contains(name));
			IS_TRUE(!keys.contains(name));
			keys.insert(name);
		}
		int gt = names.indexOf("GT");
		IS_TRUE(gt<=0);
		for (int sample=9; sample<columns; ++sample)
		{
			QByteArrayList values = fields[sample].split(':');
			IS_TRUE(values.size()<=names.size());
			int ploidy = 0;
			if (gt==0 && values[0]!=".")
			{
				QByteArrayList indices = QByteArray(values[0]).replace('|', '/').split('/');
				ploidy = indices.size();
				for (const QByteArray& index : indices)
				{
					if (index==".") continue;
					bool ok;
					int allele = index.toInt(&ok);
					IS_TRUE(ok && allele>=0 && allele<alleles);
				}
			}
			for (int f=0; f<values.size(); ++f)
			{
				if (f!=gt) checkValue(values[f], format[names[f]], alleles, ploidy);
			}
		}
	}
	IS_TRUE(columns>=8);
}
}

TEST_CLASS(VcfAllelicPrimitives_Test)
{
private:
	// Decomposition follows vcflib v1.0.3 -kg; annotations are corrected and
	// independently reviewed instead of reproducing the upstream output bugs.
	TEST_METHOD(decomposition)
	{
		EXECUTE("VcfAllelicPrimitives", "-in " + TESTDATA("data_in/VcfAllelicPrimitives_in1.vcf") + " -out out/VcfAllelicPrimitives_out1.vcf");
		COMPARE_FILES("out/VcfAllelicPrimitives_out1.vcf", TESTDATA("data_out/VcfAllelicPrimitives_out1.vcf"));
		checkAnnotations("out/VcfAllelicPrimitives_out1.vcf");
	}

	TEST_METHOD(edge_cases)
	{
		EXECUTE("VcfAllelicPrimitives", "-in " + TESTDATA("data_in/VcfAllelicPrimitives_in2.vcf") + " -out out/VcfAllelicPrimitives_out2.vcf");
		COMPARE_FILES("out/VcfAllelicPrimitives_out2.vcf", TESTDATA("data_out/VcfAllelicPrimitives_out2.vcf"));
		checkAnnotations("out/VcfAllelicPrimitives_out2.vcf");
	}

	TEST_METHOD(sites_only)
	{
		EXECUTE("VcfAllelicPrimitives", "-in " + TESTDATA("data_in/VcfAllelicPrimitives_in3.vcf") + " -out out/VcfAllelicPrimitives_out3.vcf");
		COMPARE_FILES("out/VcfAllelicPrimitives_out3.vcf", TESTDATA("data_out/VcfAllelicPrimitives_out3.vcf"));
		checkAnnotations("out/VcfAllelicPrimitives_out3.vcf");
	}

	TEST_METHOD(annotation_remapping)
	{
		EXECUTE("VcfAllelicPrimitives", "-in " + TESTDATA("data_in/VcfAllelicPrimitives_in4.vcf") + " -out out/VcfAllelicPrimitives_out4.vcf");
		COMPARE_FILES("out/VcfAllelicPrimitives_out4.vcf", TESTDATA("data_out/VcfAllelicPrimitives_out4.vcf"));
		checkAnnotations("out/VcfAllelicPrimitives_out4.vcf");
	}

	TEST_METHOD(delayed_stdin)
	{
		QFile input(TESTDATA("data_in/VcfAllelicPrimitives_in3.vcf"));
		IS_TRUE(input.open(QIODevice::ReadOnly));
		QByteArray data = input.readAll();
		//Also cover a final record without a newline.
		while (data.endsWith('\n') || data.endsWith('\r')) data.chop(1);
		int header_start = data.indexOf("#CHROM");
		IS_TRUE(header_start>=0);
		int header_end = data.indexOf('\n', header_start)+1;
		IS_TRUE(header_end>header_start);

		QString tool = QFile::exists("VcfAllelicPrimitives.exe") ? "VcfAllelicPrimitives.exe" : "VcfAllelicPrimitives";
		QProcess process;
		process.start(QDir::current().absoluteFilePath(tool), {"-out", "out/VcfAllelicPrimitives_delayed.vcf"});
		IS_TRUE(process.waitForStarted());
		//An open pipe with no available data is not EOF.
		IS_FALSE(process.waitForFinished(200));
		//Pause both in the middle of the column header and between header and records.
		QByteArrayList chunks{data.left(header_start+3), data.mid(header_start+3, header_end-header_start-3), data.mid(header_end)};
		for (const QByteArray& chunk : chunks)
		{
			I_EQUAL(process.write(chunk), chunk.size());
			while (process.bytesToWrite()>0) IS_TRUE(process.waitForBytesWritten());
			IS_FALSE(process.waitForFinished(200));
		}
		process.closeWriteChannel();
		IS_TRUE(process.waitForFinished());
		I_EQUAL(process.exitStatus(), QProcess::NormalExit);
		I_EQUAL(process.exitCode(), 0);
		COMPARE_FILES("out/VcfAllelicPrimitives_delayed.vcf", TESTDATA("data_out/VcfAllelicPrimitives_out3.vcf"));
	}

	TEST_METHOD(stdin_without_column_header)
	{
		QString tool = QFile::exists("VcfAllelicPrimitives.exe") ? "VcfAllelicPrimitives.exe" : "VcfAllelicPrimitives";
		for (const QByteArray& data : QByteArrayList{QByteArray(), "##fileformat=VCFv4.2\n"})
		{
			QProcess process;
			process.setProcessChannelMode(QProcess::MergedChannels);
			process.start(QDir::current().absoluteFilePath(tool), QStringList());
			IS_TRUE(process.waitForStarted());
			if (!data.isEmpty()) I_EQUAL(process.write(data), data.size());
			process.closeWriteChannel();
			IS_TRUE(process.waitForFinished());
			I_EQUAL(process.exitStatus(), QProcess::NormalExit);
			IS_TRUE(process.exitCode()!=0);
			IS_TRUE(process.readAll().contains("Missing VCF column header"));
		}
	}

};
