#include "ToolBase.h"
#include "BamReader.h"
#include "BamWriter.h"
#include "FastaFileIndex.h"
#include "VersatileFile.h"
#include "Helper.h"
#include "Settings.h"
#include <QThreadPool>
#include <QSemaphore>
#include <QVarLengthArray>
#include <QElapsedTimer>
#include <memory>
#include <algorithm>
#include <vector>

//Heterozygous variant with two different alleles in the genotype (biallelic '0/1' or multi-allelic, e.g. '1/2'): phased variants are used to tag reads, unphased variants are phased by the tagged reads.
struct HapVariant
{
	int pos; //0-based position of the first REF base
	QByteArray ref;
	int gt_allele[2]; //allele indices of the genotype, sorted (e.g. 0 and 1 for '0/1', 1 and 2 for '1/2')
	QByteArray allele[2]; //sequences of the two genotype alleles (REF for index 0)
	int ps; //phase set (phased variants only)
	bool second_on_hp1; //phased variants only: the second genotype allele is on haplotype 1 (e.g. GT '1|0' or '2|1')
	int index; //unphased variants: index in the list of variants to phase, -1 for phased variants
};

//Reference sequence and variants of one chromosome (shared read-only by the worker threads)
struct ChromosomeData
{
	Sequence seq;
	QVector<HapVariant> vars; //sorted by position
};

//Vote of a tagged read for the phase of an unphased variant
struct Vote
{
	int index; //index of the variant to phase
	int ps; //phase set of the read
	int orientation; //0: first genotype allele on haplotype 1 (e.g. GT '0|1'), 1: second genotype allele on haplotype 1 (e.g. GT '1|0')
};

//Read statistics
struct ReadStats
{
	long long total = 0;
	long long skipped = 0; //unmapped, secondary, supplementary (unless tagged), low mapping quality, or chromosome without variants
	long long no_variant = 0; //no phased variant with detected allele
	long long undecided = 0; //tie or fraction of the assigned haplotype below threshold
	long long multiple_ps = 0; //tagged reads with variants of several phase sets
	long long hp1 = 0;
	long long hp2 = 0;

	void add(const ReadStats& rhs)
	{
		total += rhs.total;
		skipped += rhs.skipped;
		no_variant += rhs.no_variant;
		undecided += rhs.undecided;
		multiple_ps += rhs.multiple_ps;
		hp1 += rhs.hp1;
		hp2 += rhs.hp2;
	}
};

//Parameters used by the worker threads
struct Parameters
{
	int min_mapq;
	int window;
	double read_min_frac;
	bool tag_supplementary;
	bool collect_votes; //collect votes of tagged reads for unphased variants
};

//Batch of consecutive alignments of one chromosome
struct Batch
{
	std::vector<BamAlignment> als;
	int count = 0;
	std::shared_ptr<const ChromosomeData> chr;
	QVector<Vote> votes;
	ReadStats stats;
	QString error;
	QSemaphore done;

	Batch(int size)
		: als(size)
	{
	}
};

//Variant covered by an alignment: index of the variant and split position in the CIGAR (see whatshap)
struct Hit
{
	int var;
	int cigar_index;
	int consumed;
	int query_pos;
};

//One step of the computation of the query length of a CIGAR prefix that covers 'target' reference bases (see whatshap 'cigar_prefix_length'). Returns true when done.
static inline bool prefixStep(int op, int len, int target, int& ref_bases, int& query_bases)
{
	if (op==BAM_CMATCH || op==BAM_CEQUAL || op==BAM_CDIFF)
	{
		ref_bases += len;
		query_bases += len;
		if (ref_bases>=target)
		{
			query_bases += target - ref_bases;
			ref_bases = target;
			return true;
		}
	}
	else if (op==BAM_CDEL)
	{
		ref_bases += len;
		if (ref_bases>=target)
		{
			ref_bases = target;
			return true;
		}
	}
	else if (op==BAM_CINS)
	{
		query_bases += len;
	}
	else if (op==BAM_CREF_SKIP)
	{
		ref_bases = target;
		return true;
	}
	return false; //soft/hard clipping and padding
}

//Levenshtein distance (unit costs)
static int editDistance(const char* a, int n, const char* b, int m, std::vector<int>& row)
{
	row.resize(m+1);
	for (int j=0; j<=m; ++j) row[j] = j;
	for (int i=1; i<=n; ++i)
	{
		int diag = row[0];
		row[0] = i;
		const char ca = a[i-1];
		for (int j=1; j<=m; ++j)
		{
			int tmp = row[j];
			int cost = diag + (ca==b[j-1] ? 0 : 1);
			int del = row[j] + 1;
			int ins = row[j-1] + 1;
			row[j] = std::min(cost, std::min(del, ins));
			diag = tmp;
		}
	}
	return row[m];
}

//Thread-local buffers
struct Buffers
{
	QVector<Hit> hits;
	std::vector<char> query;
	std::vector<char> hap;
	std::vector<int> row;
};

//Builds the haplotype sequence of one allele between 'ref_start' and 'ref_end'.
static void buildHaplotype(std::vector<char>& hap, const char* ref_data, int ref_start, int ref_end, int pos, int ref_len, const QByteArray& allele)
{
	hap.clear();
	hap.insert(hap.end(), ref_data + ref_start, ref_data + pos);
	hap.insert(hap.end(), allele.constData(), allele.constData() + allele.length());
	if (pos + ref_len < ref_end) hap.insert(hap.end(), ref_data + pos + ref_len, ref_data + ref_end);
}

//Detects the allele of a variant in a read by re-alignment of the read sequence around the variant to the haplotypes of the two genotype alleles (see whatshap 'realign').
//Returns 0 for the first genotype allele (REF for '0/1'), 1 for the second one and -1 if undecided.
static int detectAllele(const BamAlignment& al, const CigarData& cigar, const Hit& hit, const HapVariant& v, const Sequence& seq, int window, Buffers& buffers)
{
	const int op_split = cigar.opType(hit.cigar_index);
	const int len_split = cigar.opLength(hit.cigar_index);

	//left part: 'window' reference bases before the variant
	int left_ref = 0;
	int left_query = 0;
	bool done = false;
	if (hit.consumed>0) done = prefixStep(op_split, hit.consumed, window, left_ref, left_query);
	for (int c=hit.cigar_index-1; c>=0 && !done; --c)
	{
		done = prefixStep(cigar.opType(c), cigar.opLength(c), window, left_ref, left_query);
	}

	//right part: REF allele plus 'window' reference bases
	const int ref_len = v.ref.length();
	int right_ref = 0;
	int right_query = 0;
	done = false;
	if (hit.consumed<len_split) done = prefixStep(op_split, len_split - hit.consumed, ref_len + window, right_ref, right_query);
	for (int c=hit.cigar_index+1; c<(int)cigar.size() && !done; ++c)
	{
		done = prefixStep(cigar.opType(c), cigar.opLength(c), ref_len + window, right_ref, right_query);
	}

	//check bounds
	const int ref_start = v.pos - left_ref;
	const int ref_end = v.pos + right_ref;
	if (ref_start<0 || ref_end>seq.length()) return -1;
	const int query_start = hit.query_pos - left_query;
	const int query_end = hit.query_pos + right_query;
	if (query_start<0 || query_end>al.length() || query_end<=query_start) return -1;

	//query sequence
	std::vector<char>& query = buffers.query;
	query.resize(query_end - query_start);
	for (int i=query_start; i<query_end; ++i)
	{
		query[i-query_start] = al.base(i);
	}

	//haplotypes of the two genotype alleles
	const char* ref_data = seq.constData();
	int dist[2];
	for (int a=0; a<2; ++a)
	{
		if (v.gt_allele[a]==0)
		{
			dist[a] = editDistance(query.data(), query.size(), ref_data + ref_start, ref_end - ref_start, buffers.row);
		}
		else
		{
			buildHaplotype(buffers.hap, ref_data, ref_start, ref_end, v.pos, ref_len, v.allele[a]);
			dist[a] = editDistance(query.data(), query.size(), buffers.hap.data(), buffers.hap.size(), buffers.row);
		}
	}
	if (dist[0]<dist[1]) return 0;
	if (dist[1]<dist[0]) return 1;
	return -1;
}

//Tags the alignments of a batch and collects the votes of tagged reads for unphased variants.
static void processBatch(Batch* batch, const Parameters& params)
{
	Buffers buffers;
	const ChromosomeData* chr = batch->chr.get();
	ReadStats& stats = batch->stats;

	for (int a=0; a<batch->count; ++a)
	{
		BamAlignment& al = batch->als[a];
		++stats.total;

		//remove haplotype tags of previous runs (whatshap: HP/PS/PC, LongPhase: HP/PS/PQ)
		al.removeTag("HP");
		al.removeTag("PS");
		al.removeTag("PC");
		al.removeTag("PQ");

		if (chr==nullptr || al.isUnmapped() || al.isSecondaryAlignment() || (al.isSupplementaryAlignment() && !params.tag_supplementary) || al.mappingQuality()<params.min_mapq)
		{
			++stats.skipped;
			continue;
		}

		//determine covered variants (see whatshap '_iterate_cigar')
		const QVector<HapVariant>& vars = chr->vars;
		const int n = vars.count();
		const CigarData cigar = al.cigarData();
		QVector<Hit>& hits = buffers.hits;
		hits.clear();
		int ref_pos = al.start() - 1;
		int query_pos = 0;
		int j = std::lower_bound(vars.cbegin(), vars.cend(), ref_pos, [](const HapVariant& v, int pos){ return v.pos<pos; }) - vars.cbegin();
		for (uint32_t c=0; c<cigar.size() && j<n; ++c)
		{
			const int op = cigar.opType(c);
			const int len = cigar.opLength(c);
			if (op==BAM_CMATCH || op==BAM_CEQUAL || op==BAM_CDIFF)
			{
				while (j<n && vars[j].pos<ref_pos+len)
				{
					hits.append(Hit{j, (int)c, vars[j].pos-ref_pos, query_pos+vars[j].pos-ref_pos});
					++j;
				}
				query_pos += len;
				ref_pos += len;
			}
			else if (op==BAM_CINS)
			{
				if (j<n && vars[j].pos==ref_pos)
				{
					hits.append(Hit{j, (int)c, 0, query_pos});
					++j;
				}
				query_pos += len;
			}
			else if (op==BAM_CDEL)
			{
				while (j<n && vars[j].pos<ref_pos+len)
				{
					hits.append(Hit{j, (int)c, vars[j].pos-ref_pos, query_pos});
					++j;
				}
				ref_pos += len;
			}
			else if (op==BAM_CREF_SKIP)
			{
				while (j<n && vars[j].pos<ref_pos+len) ++j;
				ref_pos += len;
			}
			else if (op==BAM_CSOFT_CLIP)
			{
				query_pos += len;
			}
		}

		//count haplotype support per phase set
		struct PsCount
		{
			int ps;
			int hp1;
			int hp2;
		};
		QVarLengthArray<PsCount, 4> ps_counts;
		for (const Hit& hit : hits)
		{
			const HapVariant& v = vars[hit.var];
			if (v.index>=0) continue;
			int allele = detectAllele(al, cigar, hit, v, chr->seq, params.window, buffers);
			if (allele<0) continue;
			bool on_hp1 = (allele==1)==v.second_on_hp1;
			int i = 0;
			while (i<ps_counts.count() && ps_counts[i].ps!=v.ps) ++i;
			if (i==ps_counts.count()) ps_counts.append(PsCount{v.ps, 0, 0});
			if (on_hp1) ++ps_counts[i].hp1;
			else ++ps_counts[i].hp2;
		}
		if (ps_counts.isEmpty())
		{
			++stats.no_variant;
			continue;
		}

		//assign the read to the phase set with the highest support for one haplotype (first one on ties, see whatshap)
		int best = 0;
		for (int i=1; i<ps_counts.count(); ++i)
		{
			if (std::max(ps_counts[i].hp1, ps_counts[i].hp2) > std::max(ps_counts[best].hp1, ps_counts[best].hp2)) best = i;
		}
		const PsCount& count = ps_counts[best];
		int max = std::max(count.hp1, count.hp2);
		if (count.hp1==count.hp2 || (double)max/(count.hp1+count.hp2) < params.read_min_frac)
		{
			++stats.undecided;
			continue;
		}
		const int hp = count.hp1>count.hp2 ? 1 : 2;
		if (ps_counts.count()>1) ++stats.multiple_ps;
		if (hp==1) ++stats.hp1;
		else ++stats.hp2;
		al.setTagInt("HP", hp);
		al.setTagInt("PS", count.ps);

		//votes for unphased variants (duplicates are tagged, but do not vote)
		if (al.isDuplicate() || !params.collect_votes) continue;
		for (const Hit& hit : hits)
		{
			const HapVariant& v = vars[hit.var];
			if (v.index<0) continue;
			int allele = detectAllele(al, cigar, hit, v, chr->seq, params.window, buffers);
			if (allele<0) continue;
			batch->votes.append(Vote{v.index, count.ps, (hp-1) ^ allele});
		}
	}
}

//Votes for one variant to phase, per phase set
struct VoteCount
{
	int ps;
	int count[2]; //per orientation
};

//Result for a variant to phase
struct PhaseResult
{
	int ps = 0; //0 if not phased
	int orientation = 0;
};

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
		setDescription("Assigns long reads to haplotypes and phases unphased variants by the assigned reads.");
		setExtendedDescription(QStringList()
							   << "Combines 'whatshap haplotag' and 'whatshap haplotagphase':"
							   << "1) Haplotagging: Each read is assigned to the haplotype (HP tag) and phase set (PS tag) supported by most heterozygous phased variants (GT '0|1' or '1|0' with PS) of the VCF file."
							   << "   Alleles are detected by re-alignment of the read sequence around the variant to the haplotypes of the two genotype alleles (REF and ALT for '0/1'), as in whatshap."
							   << "   Phased multi-allelic variants (e.g. GT '1|2') are used for tagging as well."
							   << "2) Phasing: Unphased heterozygous PASS variants (GT '0/1', or e.g. '1/2' for multi-allelic variants) are phased by the alleles observed in the tagged reads, if enough reads agree on phase set and orientation."
							   << "3) Re-tagging: The reads are tagged again in a second pass over the BAM/CRAM file, using the phased variants of the VCF file and the variants phased in step 2."
							   << "   This tags reads that cover no phased variant of the input, e.g. reads that only cover indels phased in step 2. Use 'single_pass' to skip it (output BAM/CRAM written in the first pass)."
							   << "Phased variants and all other VCF records are written unchanged. HP/PS/PC/PQ tags of previous runs are removed from all reads."
							   << "Only the first sample of the VCF file is used.");
		addInfile("in", "Input BAM/CRAM file (sorted by position).", false);
		addInfile("vcf", "Input VCF file with phased variants (plain text or gzipped).", false);
		addOutfile("out", "Output BAM/CRAM file with haplotype tags.", false);
		addOutfile("out_vcf", "Output VCF file with phased variants.", false);
		//optional
		addInfile("ref", "Reference genome FASTA file. If unset, 'reference_genome' from the 'settings.ini' file is used.", true);
		addInt("min_mapq", "Minimum mapping quality of reads used for tagging and phasing.", true, 20);
		addInt("window", "Number of reference bases left and right of a variant used for allele detection by re-alignment.", true, 10);
		addFloat("read_min_frac", "Minimum fraction of detected phased variants of a read that support the assigned haplotype (reads with ties are never tagged).", true, 0.0);
		addFloat("var_min_frac", "Minimum fraction of votes of tagged reads for phase set and orientation of an unphased variant.", true, 0.7);
		addInt("var_min_reads", "Minimum number of tagged reads that vote for phase set and orientation of an unphased variant.", true, 1);
		addFlag("tag_supplementary", "Tag supplementary alignments independently (by their own variants). By default, they are not tagged.");
		addFlag("single_pass", "One pass over the BAM/CRAM file: reads are tagged only with the phased variants of the input VCF (no re-tagging with the variants phased by the tagged reads).");
		addInt("threads", "Number of threads used.", true, 1);

		changeLog(2026, 12, 9, "Phasing of multi-allelic variants (e.g. GT '1/2').");
		changeLog(2026, 12, 5, "Initial version.");
	}

	virtual void main()
	{
		//init
		QTextStream out(stdout);
		QString ref_file = getInfile("ref");
		if (ref_file=="") ref_file = Settings::string("reference_genome", true);
		if (ref_file=="") THROW(CommandLineParsingException, "Reference genome FASTA unset in both command-line and settings.ini file!");
		Parameters params;
		params.min_mapq = getInt("min_mapq");
		params.window = getInt("window");
		params.read_min_frac = getFloat("read_min_frac");
		params.tag_supplementary = getFlag("tag_supplementary");
		params.collect_votes = true;
		const bool single_pass = getFlag("single_pass");
		const double var_min_frac = getFloat("var_min_frac");
		const int var_min_reads = getInt("var_min_reads");
		const int threads = std::max(1, getInt("threads"));
		QElapsedTimer timer;
		timer.start();

		//load variants
		QHash<QByteArray, QVector<HapVariant>> vars_by_chr;
		QVector<int> phase_lines; //record number of each variant to phase
		int c_phased = 0;
		loadVariants(getInfile("vcf"), vars_by_chr, phase_lines, c_phased);
		out << "Phased variants used for tagging: " << c_phased << Qt::endl;
		out << "Unphased variants to phase: " << phase_lines.count() << Qt::endl;
		out << "Loading variants took " << Helper::elapsedTime(timer) << Qt::endl;

		//tag reads and collect votes (the output BAM is written in this pass only with 'single_pass')
		timer.restart();
		QVector<QVarLengthArray<VoteCount, 1>> votes(phase_lines.count());
		ReadStats stats;
		tagReads(getInfile("in"), single_pass ? getOutfile("out") : "", ref_file, params, threads, vars_by_chr, votes, stats);
		if (!single_pass) out << "First pass (tagging with the phased variants of the input VCF):" << Qt::endl;
		printReadStats(out, stats, params);
		out << "Tagging reads took " << Helper::elapsedTime(timer) << Qt::endl;

		//phase variants by votes
		timer.restart();
		QVector<PhaseResult> results(phase_lines.count());
		int c_no_votes = 0;
		int c_low_reads = 0;
		int c_ambiguous = 0;
		int c_phased_new = 0;
		for (int i=0; i<votes.count(); ++i)
		{
			int total = 0;
			int best_count = 0;
			int best_ps = 0;
			int best_orientation = 0;
			for (const VoteCount& vc : votes[i])
			{
				for (int o=0; o<2; ++o)
				{
					total += vc.count[o];
					if (vc.count[o]>best_count)
					{
						best_count = vc.count[o];
						best_ps = vc.ps;
						best_orientation = o;
					}
				}
			}
			if (total==0) ++c_no_votes;
			else if (best_count<var_min_reads) ++c_low_reads;
			else if ((double)best_count/total < var_min_frac) ++c_ambiguous;
			else
			{
				results[i].ps = best_ps;
				results[i].orientation = best_orientation;
				++c_phased_new;
			}
		}
		out << "Unphased variants phased by tagged reads: " << c_phased_new << Qt::endl;
		out << "  not phased - no votes: " << c_no_votes << Qt::endl;
		out << "  not phased - less than " << var_min_reads << " votes for best phase: " << c_low_reads << Qt::endl;
		out << "  not phased - less than " << QString::number(100.0*var_min_frac) << "% of votes for best phase: " << c_ambiguous << Qt::endl;

		//second pass: tag reads with the phased variants of the input VCF and the variants phased by the tagged reads
		if (!single_pass)
		{
			timer.restart();
			for (auto it=vars_by_chr.begin(); it!=vars_by_chr.end(); ++it)
			{
				for (HapVariant& v : it.value())
				{
					if (v.index<0) continue;
					const PhaseResult& result = results[v.index];
					if (result.ps==0) continue;
					v.ps = result.ps;
					v.second_on_hp1 = result.orientation==1;
					v.index = -1;
				}
			}
			params.collect_votes = false;
			QVector<QVarLengthArray<VoteCount, 1>> no_votes;
			ReadStats stats2;
			tagReads(getInfile("in"), getOutfile("out"), ref_file, params, threads, vars_by_chr, no_votes, stats2);
			out << "Second pass (tagging with the phased variants of the input VCF and the " << c_phased_new << " variants phased by tagged reads):" << Qt::endl;
			printReadStats(out, stats2, params);
			out << "Re-tagging reads took " << Helper::elapsedTime(timer) << Qt::endl;
		}

		//write VCF
		writeVariants(getInfile("vcf"), getOutfile("out_vcf"), phase_lines, results);
		out << "Writing VCF took " << Helper::elapsedTime(timer) << Qt::endl;
	}

private:

	static void printReadStats(QTextStream& out, const ReadStats& stats, const Parameters& params)
	{
		out << "Reads: " << stats.total << Qt::endl;
		out << "  not used (unmapped, secondary, supplementary, MAPQ<" << params.min_mapq << " or no variants on chromosome): " << stats.skipped << Qt::endl;
		out << "  no detected phased variant: " << stats.no_variant << Qt::endl;
		out << "  undecided haplotype: " << stats.undecided << Qt::endl;
		out << "  tagged HP1: " << stats.hp1 << Qt::endl;
		out << "  tagged HP2: " << stats.hp2 << Qt::endl;
		out << "  tagged with variants of several phase sets: " << stats.multiple_ps << Qt::endl;
	}

	//Parses the genotype and phase set of the first sample. Returns false if the record has no GT.
	static bool parseSample(const QByteArrayList& parts, QByteArray& gt, QByteArray& ps)
	{
		if (parts.count()<10) return false;
		QByteArrayList format = parts[8].split(':');
		QByteArrayList sample = parts[9].split(':');
		int i_gt = format.indexOf("GT");
		if (i_gt<0 || i_gt>=sample.count()) return false;
		gt = sample[i_gt];
		int i_ps = format.indexOf("PS");
		ps = (i_ps>=0 && i_ps<sample.count()) ? sample[i_ps] : "";
		return true;
	}

	//Returns if the allele is a plain sequence (no symbolic allele, breakend or spanning deletion '*').
	static bool isSequence(const QByteArray& allele)
	{
		if (allele.isEmpty()) return false;
		for (char c : allele) if (c!='A' && c!='C' && c!='G' && c!='T' && c!='N') return false;
		return true;
	}

	//Parses a diploid genotype with two different allele indices (e.g. '0/1', '2|1'). Returns false otherwise (haploid, missing or homozygous alleles).
	//'first' and 'second' are the alleles in the order of the genotype.
	static bool parseHetGenotype(const QByteArray& gt, int alt_count, int& first, int& second, bool& phased)
	{
		int sep = gt.indexOf('|');
		phased = sep>=0;
		if (!phased) sep = gt.indexOf('/');
		if (sep<0) return false;
		bool ok1 = false;
		bool ok2 = false;
		first = gt.left(sep).toInt(&ok1);
		second = gt.mid(sep+1).toInt(&ok2);
		if (!ok1 || !ok2 || first==second) return false;
		if (first<0 || second<0 || first>alt_count || second>alt_count) return false;
		return true;
	}

	static void loadVariants(QString vcf, QHash<QByteArray, QVector<HapVariant>>& vars_by_chr, QVector<int>& phase_lines, int& c_phased)
	{
		VersatileFile file(vcf);
		file.open();
		int record = -1;
		while (!file.atEnd())
		{
			QByteArray line = file.readLine(true);
			if (line.isEmpty() || line.startsWith('#')) continue;
			++record;

			QByteArrayList parts = line.split('\t');
			if (parts.count()<10) continue;
			QByteArray ref = parts[3].toUpper();
			QByteArrayList alts = parts[4].toUpper().split(',');
			if (!isSequence(ref)) continue;
			QByteArray gt;
			QByteArray ps_str;
			if (!parseSample(parts, gt, ps_str)) continue;
			int first = 0;
			int second = 0;
			bool phased = false;
			if (!parseHetGenotype(gt, alts.count(), first, second, phased)) continue;

			HapVariant v;
			v.pos = parts[1].toInt() - 1;
			v.ref = ref;
			v.gt_allele[0] = std::min(first, second);
			v.gt_allele[1] = std::max(first, second);
			bool valid = true;
			for (int a=0; a<2; ++a)
			{
				v.allele[a] = v.gt_allele[a]==0 ? ref : alts[v.gt_allele[a]-1];
				if (!isSequence(v.allele[a]) || (v.gt_allele[a]>0 && v.allele[a]==ref)) valid = false;
			}
			if (!valid) continue;
			v.ps = 0;
			v.second_on_hp1 = false;
			v.index = -1;
			if (phased)
			{
				bool ok = false;
				v.ps = ps_str.toInt(&ok);
				if (!ok) continue; //phased without phase set: not used
				v.second_on_hp1 = first==v.gt_allele[1];
				++c_phased;
			}
			else
			{
				if (parts[6]!="PASS" && parts[6]!=".") continue;
				v.index = phase_lines.count();
				phase_lines << record;
			}
			vars_by_chr[parts[0]].append(v);
		}

		//sort by position
		for (auto it=vars_by_chr.begin(); it!=vars_by_chr.end(); ++it)
		{
			std::stable_sort(it.value().begin(), it.value().end(), [](const HapVariant& a, const HapVariant& b){ return a.pos<b.pos; });
		}
	}

	//Tags the reads and collects the votes of tagged reads for unphased variants. If 'out' is empty, no BAM/CRAM file is written.
	static void tagReads(QString in, QString out, QString ref_file, const Parameters& params, int threads, const QHash<QByteArray, QVector<HapVariant>>& vars_by_chr, QVector<QVarLengthArray<VoteCount, 1>>& votes, ReadStats& stats)
	{
		BamReader reader(in, ref_file, threads);
		std::unique_ptr<BamWriter> writer;
		if (!out.isEmpty())
		{
			writer.reset(new BamWriter(out, ref_file, threads));
			writer->writeHeader(reader);
		}
		FastaFileIndex reference(ref_file);

		QThreadPool pool;
		pool.setMaxThreadCount(threads);
		const int batch_size = 500;
		const int max_in_flight = 2 * threads + 2;
		QList<Batch*> queue;
		QList<Batch*> free_batches;
		BamAlignment carry; //first alignment of the next chromosome
		bool has_carry = false;
		bool eof = false;
		int current_tid = -2;
		std::shared_ptr<const ChromosomeData> current_chr;

		while (true)
		{
			//read batches and start processing
			while (!eof && queue.count()<max_in_flight)
			{
				Batch* batch = free_batches.isEmpty() ? new Batch(batch_size) : free_batches.takeLast();
				batch->count = 0;
				batch->votes.clear();
				batch->stats = ReadStats();
				batch->error.clear();
				if (has_carry)
				{
					batch->als[0] = carry;
					batch->count = 1;
					has_carry = false;
				}
				while (batch->count<batch_size)
				{
					BamAlignment& al = batch->als[batch->count];
					if (!reader.getNextAlignment(al))
					{
						eof = true;
						break;
					}
					if (batch->count>0 && al.chromosomeID()!=batch->als[0].chromosomeID())
					{
						carry = al;
						has_carry = true;
						break;
					}
					++batch->count;
				}
				if (batch->count==0)
				{
					free_batches << batch;
					break;
				}

				//chromosome data (loaded when the chromosome changes)
				int tid = batch->als[0].chromosomeID();
				if (tid!=current_tid)
				{
					current_tid = tid;
					current_chr.reset();
					if (tid>=0)
					{
						QByteArray chr_name = reader.chromosome(tid).str();
						if (vars_by_chr.contains(chr_name))
						{
							std::shared_ptr<ChromosomeData> data = std::make_shared<ChromosomeData>();
							data->vars = vars_by_chr.value(chr_name);
							data->seq = reference.seq(chr_name);
							current_chr = data;
						}
					}
				}
				batch->chr = current_chr;

				pool.start([batch, &params]()
				{
					try
					{
						processBatch(batch, params);
					}
					catch (Exception& e)
					{
						batch->error = e.message();
					}
					catch (std::exception& e)
					{
						batch->error = e.what();
					}
					batch->done.release();
				});
				queue << batch;
			}
			if (queue.isEmpty()) break;

			//write the oldest batch when it is done
			Batch* batch = queue.takeFirst();
			batch->done.acquire();
			if (!batch->error.isEmpty()) THROW(Exception, "Error while processing alignments: " + batch->error);
			if (writer)
			{
				for (int a=0; a<batch->count; ++a)
				{
					writer->writeAlignment(batch->als[a]);
				}
			}
			for (const Vote& vote : batch->votes)
			{
				QVarLengthArray<VoteCount, 1>& counts = votes[vote.index];
				int i = 0;
				while (i<counts.count() && counts[i].ps!=vote.ps) ++i;
				if (i==counts.count()) counts.append(VoteCount{vote.ps, {0, 0}});
				++counts[i].count[vote.orientation];
			}
			stats.add(batch->stats);
			batch->chr.reset();
			free_batches << batch;
		}
		qDeleteAll(free_batches);
	}

	static void writeVariants(QString in, QString out_file, const QVector<int>& phase_lines, const QVector<PhaseResult>& results)
	{
		VersatileFile file(in);
		file.open();
		QSharedPointer<QFile> out = Helper::openFileForWriting(out_file);
		bool ps_header = false;
		int record = -1;
		int next = 0; //index of the next variant to phase
		while (!file.atEnd())
		{
			QByteArray line = file.readLine(true);
			if (line.isEmpty()) continue;
			if (line.startsWith("##"))
			{
				if (line.startsWith("##FORMAT=<ID=PS,")) ps_header = true;
				out->write(line + "\n");
				continue;
			}
			if (line.startsWith('#'))
			{
				if (!ps_header) out->write("##FORMAT=<ID=PS,Number=1,Type=Integer,Description=\"Phase set identifier\">\n");
				out->write(line + "\n");
				continue;
			}
			++record;

			if (next<phase_lines.count() && phase_lines[next]==record)
			{
				const PhaseResult& result = results[next];
				++next;
				if (result.ps!=0)
				{
					QByteArrayList parts = line.split('\t');
					QByteArrayList format = parts[8].split(':');
					int i_ps = format.indexOf("PS");
					if (i_ps<0)
					{
						format << "PS";
						i_ps = format.count() - 1;
						parts[8] = format.join(':');
						for (int s=10; s<parts.count(); ++s) parts[s] += ":.";
					}
					QByteArrayList sample = parts[9].split(':');
					while (sample.count()<format.count()) sample << ".";
					//genotype alleles in sorted order (orientation 0: first allele on haplotype 1)
					const int i_gt = format.indexOf("GT");
					QByteArray gt = sample[i_gt];
					QByteArrayList gt_parts = gt.split(gt.contains('|') ? '|' : '/');
					int a1 = gt_parts[0].toInt();
					int a2 = gt_parts[1].toInt();
					if (a1>a2) std::swap(a1, a2);
					sample[i_gt] = result.orientation==0 ? QByteArray::number(a1) + "|" + QByteArray::number(a2) : QByteArray::number(a2) + "|" + QByteArray::number(a1);
					sample[i_ps] = QByteArray::number(result.ps);
					parts[9] = sample.join(':');
					line = parts.join('\t');
				}
			}
			out->write(line + "\n");
		}
		out->close();
	}
};

#include "main.moc"

int main(int argc, char *argv[])
{
	ConcreteTool tool(argc, argv);
	return tool.execute();
}
