// Allele decomposition ported from vcflib v1.0.3 vcfallelicprimitives -kg
// and Variant::parsedAlternates; annotation handling is header-aware.
// Upstream: https://github.com/vcflib/vcflib/tree/v1.0.3
// Alignment adapted from its smithwaterman submodule (2610e259).
// Copyright (c) 2010-2020 Erik Garrison, 2020 Pjotr Prins.
// See LICENSE for the upstream license notices.
#include "ToolBase.h"
#include "Helper.h"
#include "VcfFile.h"
#include "VersatileFile.h"
#include <QMap>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
struct Allele
{
	int pos;
	QByteArray ref;
	QByteArray alt;
	QList<int> originals;
};

// Preserve the upstream scoring of IUPAC bases (N and X always mismatch).
float similarity(char a, char b)
{
	if (a=='N' || b=='N' || a=='X' || b=='X') return -9.0f;
	if (a==b) return 10.0f;
	static const QMap<char, QByteArray> ambiguity = {{'M', "AC"}, {'R', "AG"}, {'W', "AT"}, {'S', "CG"}, {'Y', "CT"}, {'K', "GT"}, {'V', "ACG"}, {'H', "ACT"}, {'D', "AGT"}, {'B', "CGT"}};
	return ambiguity.value(a).contains(b) || ambiguity.value(b).contains(a) ? 10.0f : -9.0f;
}

// Smith-Waterman-Gotoh with the original scores and tie breaking. Padding and
// the Q anchor are essential: a global alignment or prefix trimming differs.
QByteArray alignment(const QByteArray& ref, const QByteArray& alt, int padding)
{
	QByteArray r = QByteArray(padding, 'Z') + ref + QByteArray(padding, 'Z');
	QByteArray a = QByteArray(padding, 'Z') + alt + QByteArray(padding, 'Z');
	r[padding] = a[padding] = 'Q';
	const qsizetype width = a.size()+1;
	const qsizetype cells = (r.size()+1)*width;
	QVector<char> directions(cells, 0);
	QVector<int> vertical(cells, 1), horizontal(cells, 1);
	QVector<float> scores(width, 0.0f), gaps(width, -1e30f);
	float best = -1e30f;
	int best_r = 0, best_a = 0;
	for (int i=1; i<=r.size(); ++i)
	{
		float horizontal_score = -1e30f;
		float diagonal = scores[0];
		for (int j=1; j<=a.size(); ++j)
		{
			const qsizetype cell = i*width+j;
			float match = diagonal + similarity(r[i-1], a[j-1]);
			float extend = gaps[j]-6.66f, open = scores[j]-15.0f;
			gaps[j] = std::max(extend, open);
			if (extend>open) vertical[cell] = vertical[cell-width]+1;
			extend = horizontal_score-6.66f;
			open = scores[j-1]-15.0f;
			horizontal_score = std::max(extend, open);
			if (extend>open) horizontal[cell] = horizontal[cell-1]+1;
			diagonal = scores[j];
			scores[j] = std::max({0.0f, match, gaps[j], horizontal_score});
			directions[cell] = scores[j]==0 ? 0 : scores[j]==match ? 'M' : scores[j]==gaps[j] ? 'D' : 'I';
			if (scores[j]>best)
			{
				best = scores[j];
				best_r = i;
				best_a = j;
			}
		}
	}
	QByteArray ops;
	int i = best_r, j = best_a;
	while (directions[i*width+j]!=0)
	{
		const qsizetype cell = i*width+j;
		char op = directions[cell];
		int len = op=='D' ? vertical[cell] : op=='I' ? horizontal[cell] : 1;
		ops += QByteArray(len, op);
		if (op!='I') i -= len;
		if (op!='D') j -= len;
	}
	std::reverse(ops.begin(), ops.end());
	if (i!=0 || j!=0 || best_r!=r.size() || best_a!=a.size() || !ops.startsWith(QByteArray(padding, 'M')) || !ops.endsWith(QByteArray(padding, 'M')))
	{
		THROW(ArgumentException, "Could not align padded alleles: " + ref + " > " + alt);
	}
	return ops.mid(padding, ops.size()-2*padding);
}

QList<Allele> primitives(const QByteArray& ref, const QByteArray& alt, int pos, int padding)
{
	QList<Allele> result;
	QByteArray ops = alignment(ref, alt, padding);
	int r = 0, a = 0;
	for (int k=0; k<ops.size();)
	{
		char op = ops[k];
		int len = 1;
		while (k+len<ops.size() && ops[k+len]==op) ++len;
		if (op=='M')
		{
			for (int n=0; n<len; ++n) result.append({pos+r+n, ref.mid(r+n, 1), alt.mid(a+n, 1), {}});
		}
		else if (!result.isEmpty() && result.last().ref!=result.last().alt)
		{
			// An indel immediately following a mismatch belongs to that event.
			if (op=='D') result.last().ref += ref.mid(r, len);
			else result.last().alt += alt.mid(a, len);
		}
		else
		{
			result.append({pos+r-1, ref.mid(r-1, op=='D' ? len+1 : 1), alt.mid(a-1, op=='I' ? len+1 : 1), {}});
		}
		if (op!='I') r += len;
		if (op!='D') a += len;
		k += len;
	}
	return result;
}
}

class ConcreteTool : public ToolBase
{
	Q_OBJECT
public:
	ConcreteTool(int& argc, char* argv[]) : ToolBase(argc, argv) {}

	void setup() override
	{
		setDescription("Decomposes complex VCF alleles using vcflib v1.0.3's algorithm.");
		addInfile("in", "Input VCF file (optionally gzipped). If unset, reads from STDIN.", true, true);
		addOutfile("out", "Output VCF file. If unset, writes to STDOUT.", true, true);
		setExtendedDescription(QStringList()
			<< "Splits MNPs into SNPs and aligns complex alleles using Smith-Waterman. No reference genome is required."
			<< "Retains INFO and FORMAT annotations using their header Number declarations. Fixed-size and variable-size annotations are copied once."
			<< "Number=A/R values are remapped by allele. AC, AF and AD/ADF/ADR counts are summed when alleles collapse; other conflicting values become missing."
			<< "Number=G values are reordered for bijective allele mappings, using sample ploidy or the vector length. If alleles collapse, G values become missing rather than retaining invalid likelihoods."
			<< "On decomposed records, malformed annotation cardinalities become missing. Missing values remain missing. Annotations without a header definition cannot be remapped and become missing on decomposed records."
			<< "Decomposed records have ID '.' and TYPE/LEN annotations. Genotype allele indices are remapped while preserving the original phasing separators."
			<< "As in vcflib v1.0.3, biallelic records with a one-base allele or an allele longer than 200 bases are not decomposed. Symbolic alleles are left unchanged."
			<< "Output is ordered within each input record only; sort afterwards if globally sorted output is required.");
		changeLog(2026, 12, 23, "Initial implementation based on vcflib v1.0.3, with corrected INFO/FORMAT handling.");
	}

private:
	QHash<QByteArray, InfoFormatLine> info_defs_;
	QHash<QByteArray, InfoFormatLine> format_defs_;
	int columns_ = 0;

	// Bounded binomial coefficient, also used for arbitrary-ploidy Number=G order.
	static qint64 choose(int n, int k, qint64 limit)
	{
		if (k>n) return 0;
		k = std::min(k, n-k);
		qint64 value = 1;
		for (int i=1; i<=k; ++i)
		{
			value = value*(n-k+i)/i;
			if (value>limit) return limit+1;
		}
		return value;
	}

	static QByteArray combine(const QByteArrayList& values, bool sum, const QByteArray& type)
	{
		if (values.isEmpty() || values.contains(".")) return ".";
		if (sum)
		{
			if (type=="Integer")
			{
				qlonglong total = 0;
				for (const QByteArray& value : values)
				{
					bool ok;
					qlonglong count = value.toLongLong(&ok);
					if (!ok || count<0 || total>std::numeric_limits<qlonglong>::max()-count) return ".";
					total += count;
				}
				return QByteArray::number(total);
			}
			if (type=="Float")
			{
				double total = 0;
				for (const QByteArray& value : values)
				{
					bool ok;
					double count = value.toDouble(&ok);
					if (!ok || !std::isfinite(count) || count<0) return ".";
					total += count;
				}
				return std::isfinite(total) ? QByteArray::number(total, 'g', 15) : QByteArray(".");
			}
		}
		for (const QByteArray& value : values) if (value!=values[0]) return ".";
		return values[0];
	}

	static QByteArray remap(const QByteArray& value, const InfoFormatLine& def, const QVector<int>& mapping, int new_count, int ploidy, bool format)
	{
		if (value.isEmpty() || value==".") return ".";
		QByteArrayList values = value.split(',');
		for (QByteArray& item : values) if (item.isEmpty()) item = ".";
		int old_count = mapping.size();
		if (def.number=="A" || def.number=="R")
		{
			int first = def.number=="A" ? 1 : 0;
			if (values.size()!=old_count-first) return ".";
			QList<QByteArrayList> groups(new_count);
			for (int old=first; old<old_count; ++old)
			{
				if (mapping[old]>=first) groups[mapping[old]].append(values[old-first]);
			}
			bool sum = (!format && def.number=="A" && (def.id=="AC" || def.id=="AF"))
				|| (def.number=="R" && (def.id=="AD" || def.id=="ADF" || def.id=="ADR"));
			QByteArrayList out;
			for (int allele=first; allele<new_count; ++allele) out.append(combine(groups[allele], sum, def.type));
			return out.join(',');
		}
		if (def.number=="G")
		{
			// Collapsing alleles requires field-specific statistical recalculation.
			// Do not pretend that selecting or summing likelihoods is universally valid.
			QSet<int> mapped;
			for (int allele : mapping) mapped.insert(allele);
			if (old_count!=new_count || mapped.size()!=old_count || mapped.contains(-1)) return ".";
			if (ploidy==0)
			{
				for (int p=1; p<=values.size(); ++p)
				{
					qint64 count = choose(old_count+p-1, p, values.size());
					if (count==values.size()) { ploidy = p; break; }
					if (count>values.size()) break;
				}
			}
			if (ploidy==0 || choose(old_count+ploidy-1, ploidy, values.size())!=values.size()) return ".";
			QByteArrayList out(values.size(), ".");
			QVector<int> genotype(ploidy, 0);
			for (int index=0; index<values.size(); ++index)
			{
				QVector<int> translated;
				for (int allele : genotype) translated.append(mapping[allele]);
				std::sort(translated.begin(), translated.end());
				qint64 new_index = 0;
				for (int j=0; j<ploidy; ++j) new_index += choose(translated[j]+j, j+1, values.size());
				out[new_index] = values[index];
				// Enumerate nondecreasing genotypes in VCF colexicographic order.
				for (int j=0; j<ploidy; ++j)
				{
					int upper = j+1<ploidy ? genotype[j+1] : old_count-1;
					if (genotype[j]<upper)
					{
						++genotype[j];
						for (int k=0; k<j; ++k) genotype[k] = 0;
						break;
					}
				}
			}
			return out.join(',');
		}
		if (def.number==".") return values.join(',');
		bool ok;
		int count = def.number.toInt(&ok);
		return ok && count==values.size() ? values.join(',') : QByteArray(".");
	}

	QList<QByteArray> decompose(const QByteArray& line)
	{
		QByteArrayList fields = line.split('\t');
		if (fields.size()!=columns_) THROW(FileParseException, "VCF record does not match the header column count: " + line);
		bool ok = false;
		int pos = fields[VcfFile::POS].toInt(&ok);
		if (!ok || pos<1) THROW(FileParseException, "Invalid VCF position: " + line);
		const QByteArray& ref = fields[VcfFile::REF];
		QByteArrayList alts = fields[VcfFile::ALT].split(',');
		if (ref.isEmpty() || alts.contains(QByteArray())) THROW(FileParseException, "Empty VCF allele: " + line);
		if (alts.size()==1 && (ref.size()==1 || alts[0].size()==1 || ref.size()>200 || alts[0].size()>200)) return {line};

		int padding = std::max(10, int(ref.size()));
		for (const QByteArray& alt : alts)
		{
			padding = std::max(padding, int(alt.size()));
			if (alt.contains('<') || alt.contains('>') || alt.contains('[') || alt.contains(']') || alt=="*" || alt==".") return {line};
		}
		QMap<QByteArray, Allele> unique;
		for (int index=0; index<alts.size(); ++index)
		{
			for (Allele allele : primitives(ref, alts[index], pos, padding))
			{
				if (allele.ref==allele.alt) continue;
				QByteArray key = QByteArray::number(allele.pos) + ':' + allele.ref + '/' + allele.alt;
				if (!unique.contains(key)) unique.insert(key, allele);
				unique[key].originals.append(index+1);
			}
		}

		QMap<QByteArray, QByteArray> info;
		for (const QByteArray& entry : fields[VcfFile::INFO].split(';'))
		{
			if (entry=="." || entry.isEmpty()) continue;
			int eq = entry.indexOf('=');
			if (eq>=0) info[entry.left(eq)] = entry.mid(eq+1);
			else info[entry] = QByteArray(); // A flag has no value.
		}
		QByteArrayList format = fields.size()>VcfFile::FORMAT ? fields[VcfFile::FORMAT].split(':') : QByteArrayList();
		int gt_index = format.indexOf("GT");
		if (gt_index>0) THROW(FileParseException, "GT must be the first FORMAT field: " + line);
		for (int sample=VcfFile::FORMAT+1; sample<fields.size(); ++sample)
		{
			QByteArrayList values = fields[sample].split(':');
			if (values.size()>format.size()) THROW(FileParseException, "Sample has more fields than FORMAT: " + line);
			while (values.size()<format.size()) values.append(".");
			for (QByteArray& value : values) if (value.isEmpty()) value = ".";
			fields[sample] = values.join(':');
		}

		struct Record
		{
			QByteArray ref;
			QByteArrayList alts, types, lengths;
			QVector<int> mapping;
		};
		QMap<int, Record> records;
		// First find the common REF, then pad every ALT to that reference span.
		for (const Allele& allele : unique)
		{
			Record& record = records[allele.pos];
			if (record.ref.size()<allele.ref.size()) record.ref = allele.ref;
		}
		for (const Allele& allele : unique)
		{
			Record& record = records[allele.pos];
			if (record.mapping.isEmpty()) record.mapping.fill(0, alts.size()+1);
			QByteArray alt = allele.alt + record.ref.mid(allele.ref.size());
			int new_index = record.alts.indexOf(alt);
			if (new_index<0)
			{
				new_index = record.alts.size();
				record.alts.append(alt);
				int len = std::abs(int(allele.ref.size()-allele.alt.size()));
				QByteArray type;
				if (allele.ref[0]==allele.alt[0]) type = allele.ref.size()>allele.alt.size() ? "del" : "ins";
				else if (allele.ref.size()==allele.alt.size())
				{
					len = allele.ref.size();
					type = len==1 ? "snp" : "mnp";
				}
				else type = "complex";
				record.types.append(type);
				record.lengths.append(QByteArray::number(len));
			}
			for (int original : allele.originals) record.mapping[original] = new_index+1;
		}

		QList<QByteArray> result;
		for (auto it=records.cbegin(); it!=records.cend(); ++it)
		{
			const Record& record = it.value();
			int new_count = record.alts.size()+1;
			QByteArrayList out = fields;
			out[VcfFile::POS] = QByteArray::number(it.key());
			out[VcfFile::ID] = ".";
			out[VcfFile::REF] = record.ref;
			out[VcfFile::ALT] = record.alts.join(',');
			QMap<QByteArray, QByteArray> new_info;
			for (auto entry=info.cbegin(); entry!=info.cend(); ++entry)
			{
				if (entry.key()=="TYPE" || entry.key()=="LEN") continue;
				if (!info_defs_.contains(entry.key()))
				{
					new_info[entry.key()] = entry.value().isNull() ? QByteArray() : QByteArray(".");
					continue;
				}
				const InfoFormatLine& def = info_defs_[entry.key()];
				new_info[entry.key()] = def.type=="Flag" ? QByteArray() : remap(entry.value(), def, record.mapping, new_count, 0, false);
			}
			new_info["TYPE"] = record.types.join(',');
			new_info["LEN"] = record.lengths.join(',');
			QByteArrayList entries;
			for (auto entry=new_info.cbegin(); entry!=new_info.cend(); ++entry)
			{
				entries.append(entry.value().isNull() ? entry.key() : entry.key()+'='+entry.value());
			}
			out[VcfFile::INFO] = entries.join(';');
			for (int sample=VcfFile::FORMAT+1; sample<out.size(); ++sample)
			{
				QByteArrayList values = fields[sample].split(':');
				int ploidy = 0;
				if (gt_index>=0)
				{
					const QByteArray gt = values[gt_index];
					QByteArrayList alleles = QByteArray(gt).replace('|', '/').split('/');
					// A lone '.' does not establish ploidy; infer it from G vectors.
					if (gt!=".") ploidy = alleles.size();
					QByteArray translated;
					int offset = 0;
					for (const QByteArray& allele : alleles)
					{
						if (offset>0) translated += gt[offset-1];
						if (allele==".") translated += '.';
						else
						{
							int original = allele.toInt(&ok);
							if (!ok || original<0 || original>=record.mapping.size()) THROW(FileParseException, "Invalid VCF genotype: " + line);
							translated += QByteArray::number(record.mapping[original]);
						}
						offset += allele.size()+1;
					}
					values[gt_index] = translated;
				}
				for (int f=0; f<format.size(); ++f)
				{
					if (f==gt_index) continue;
					values[f] = format_defs_.contains(format[f]) ? remap(values[f], format_defs_[format[f]], record.mapping, new_count, ploidy, true) : QByteArray(".");
				}
				out[sample] = values.join(':');
			}
			result.append(out.join('\t'));
		}
		return result;
	}

	void main() override
	{
		QString in = getInfile("in"), out = getOutfile("out");
		if (!in.isEmpty() && !out.isEmpty() && QFileInfo(in).absoluteFilePath()==QFileInfo(out).absoluteFilePath()) THROW(ArgumentException, "Input and output files must be different when streaming!");
		QSharedPointer<VersatileFile> input;
		QSharedPointer<QFile> stdin_file;
		if (in.isEmpty())
		{
			// Use the descriptor to avoid mixing CRT text buffering with Qt on Windows.
			stdin_file.reset(new QFile());
			if (!stdin_file->open(0, QIODevice::ReadOnly | QIODevice::Text)) THROW(FileAccessException, "Could not open STDIN for reading!");
		}
		else
		{
			input.reset(new VersatileFile(in));
			input->open(QIODevice::ReadOnly | QIODevice::Text);
		}
		auto output = Helper::openFileForWriting(out, true);
		QSet<QByteArray> headers;
		int line_number = 0;
		while (stdin_file ? !stdin_file->atEnd() : !input->atEnd())
		{
			QByteArray line = stdin_file ? stdin_file->readLine() : input->readLine();
			++line_number;
			while (line.endsWith('\n') || line.endsWith('\r')) line.chop(1);
			if (line.isEmpty()) continue;
			if (line.startsWith('#'))
			{
				if (headers.contains(line)) continue;
				headers.insert(line);
				if (line.startsWith("##INFO=<") || line.startsWith("##FORMAT=<"))
				{
					VcfHeader parser;
					bool is_info = line.startsWith("##INFO=<");
					if (is_info) parser.setInfoLine(line, line_number);
					else parser.setFormatLine(line, line_number);
					InfoFormatLine def = is_info ? parser.infoLines().last() : parser.formatLines().last();
					if (is_info && (def.id=="TYPE" || def.id=="LEN"))
					{
						// These headers also describe records passed through unchanged.
						if (def.number!="A" || def.type!=(def.id=="TYPE" ? "String" : "Integer"))
						{
							THROW(FileParseException, "Incompatible VCF annotation definition: " + def.id);
						}
						continue;
					}
					auto& definitions = is_info ? info_defs_ : format_defs_;
					if (definitions.contains(def.id)) THROW(FileParseException, "Duplicate VCF annotation definition: " + def.id);
					definitions.insert(def.id, def);
				}
				if (line.startsWith("#CHROM"))
				{
					columns_ = line.split('\t').size();
					if (columns_<8 || columns_==9) THROW(FileParseException, "Invalid VCF column header: " + line);
					output->write("##INFO=<ID=TYPE,Number=A,Type=String,Description=\"The type of allele, either snp, mnp, ins, del, or complex.\">\n");
					output->write("##INFO=<ID=LEN,Number=A,Type=Integer,Description=\"allele length\">\n");
				}
				output->write(line+'\n');
				continue;
			}
			for (const QByteArray& record : decompose(line)) output->write(record+'\n');
		}
		if (columns_==0) THROW(FileParseException, "Missing VCF column header!");
	}
};

#include "main.moc"

int main(int argc, char* argv[])
{
	ConcreteTool tool(argc, argv);
	return tool.execute();
}
