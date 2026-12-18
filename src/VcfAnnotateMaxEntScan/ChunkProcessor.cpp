#include "ChunkProcessor.h"

#include "Exceptions.h"
#include "Transcript.h"

ChunkProcessor::ChunkProcessor(AnalysisJob& job, const MetaData& meta, const Parameters& params)
	: QObject()
	, QRunnable()
	, job_(job)
	, meta_(meta)
	, params_(params)
{
    if (params_.debug) QTextStream(stdout) << "ChunkProcessor(): " << job_.index << Qt::endl;
}

ChunkProcessor::~ChunkProcessor()
{
    if (params_.debug) QTextStream(stdout) << "~ChunkProcessor(): " << job_.index << Qt::endl;
}

bool ChunkProcessor::get_seqs(const Variant& variant, int slice_start, int length, bool is_minus_strand, Sequence& ref_seq, Sequence& alt_seq)
{
	const int slice_length = length + variant.ref().size() - 1;
	if (ref_chr_!=variant.chr() || slice_start<ref_start_ || slice_start-ref_start_+slice_length>ref_context_.size())
	{
		// The annotation pool is dedicated to this reference. Each thread reuses
		// its own seekable FASTA handle across chunks.
		thread_local FastaFileIndex reference(meta_.reference);
		// The acceptor context contains every native and SWA window for this variant.
		const int flank = MaxEntScan::windowSize(MaxEntScan::ACCEPTOR) - 1;
		ref_chr_ = variant.chr();
		ref_start_ = params_.swa ? variant.start()-flank : slice_start;
		const int ref_length = params_.swa ? 2*flank + variant.ref().size() : slice_length;
		ref_context_ = reference.seq(ref_chr_, ref_start_, ref_length);
	}
	ref_seq = ref_context_.mid(slice_start - ref_start_, slice_length);

	// An ambiguous base outside the requested slice must not invalidate it.
	const int variant_position_in_slice = variant.start() - slice_start;
	if (variant_position_in_slice+variant.ref().size()>ref_seq.size() || !MaxEntScan::onlyACGT(ref_seq)) return false;

	//get alt sequence
	alt_seq = ref_seq;
	alt_seq.replace(variant_position_in_slice, variant.ref().length(), variant.obs());

	//in case of minus strand, reverse-complement sequences
	if (is_minus_strand)
	{
		ref_seq.reverseComplement();
		alt_seq.reverseComplement();
	}

	return true;
}

QByteArray ChunkProcessor::runMES(const Variant& variant, const QVector<int>& transcripts)
{
	QByteArray annotations;
	for (int index : transcripts)
	{
		const Transcript& transcript = meta_.transcripts[index];
		const BedFile& regions = transcript.codingRegions();
		const bool minus = transcript.isMinusStrand();

		auto annotate = [&](int start, MaxEntScan::Site site)
		{
			const int length = MaxEntScan::windowSize(site);
			if (!variant.overlapsWith(start, start+length-1)) return;

			Sequence ref, alt;
			if (!get_seqs(variant, start, length, minus, ref, alt) || ref.size()!=length) return;
			if (!annotations.isEmpty()) annotations += '|';
			annotations += format_score(meta_.scores.score(ref, site)) + '&' + format_score(meta_.scores.score(alt, site)) + '&' + transcript.name();
		};

		// Coding regions are sorted by genomic position on both strands.
		for (int i=0; i<regions.count(); ++i)
		{
			const BedLine& region = regions[i];
			if (region.start()-20 > variant.end()) break;
			if (region.end()+20 < variant.start()) continue;

			if (!minus)
			{
				if (i!=0) annotate(region.start()-20, MaxEntScan::ACCEPTOR);
				if (i!=regions.count()-1) annotate(region.end()-2, MaxEntScan::DONOR);
			}
			else
			{
				if (i!=regions.count()-1) annotate(region.end()-2, MaxEntScan::ACCEPTOR);
				if (i!=0) annotate(region.start()-6, MaxEntScan::DONOR);
			}
		}
	}
	return annotations;
}

QByteArray ChunkProcessor::slidingScores(const Variant& variant, bool minus_strand, MaxEntScan::Site site)
{
	const int length = MaxEntScan::windowSize(site);
	Sequence ref, alt;
	if (!get_seqs(variant, variant.start()-length+1, 2*length-1, minus_strand, ref, alt) || ref.size()<length || alt.size()<length)
	{
		return "&&";
	}

	const auto best_ref = meta_.scores.maxScore(ref, site);
	const auto best_alt = meta_.scores.maxScore(alt, site);
	// Compare substitutions at the best alternate frame, indels at the best reference frame.
	float comparison = best_ref.first;
	if (variant.ref().size()==variant.obs().size())
	{
		comparison = meta_.scores.score(QByteArrayView(ref).sliced(best_alt.second, length), site);
	}
	return format_score(best_ref.first) + '&' + format_score(best_alt.first) + '&' + format_score(comparison);
}

QByteArray ChunkProcessor::runSWA(const Variant& variant, const QVector<int>& transcripts)
{
	QByteArray annotations;
	// Only the strand affects SWA scores. Preserve the transcript order in the VCF.
	QByteArray plus_scores, minus_scores;
	for (int index : transcripts)
	{
		const Transcript& transcript = meta_.transcripts[index];
		const bool minus = transcript.isMinusStrand();
		QByteArray& scores = minus ? minus_scores : plus_scores;
		if (scores.isEmpty())
		{
			scores = slidingScores(variant, minus, MaxEntScan::DONOR) + '&' + slidingScores(variant, minus, MaxEntScan::ACCEPTOR) + '&';
		}
		if (!annotations.isEmpty()) annotations += '|';
		annotations += scores;
		annotations += transcript.name();
	}
	return annotations;
}

QByteArray ChunkProcessor::format_score(float score) const
{
	if (score<params_.min_score) score = params_.min_score;
	return QByteArray::number(score, 'f', params_.decimals);
}

void ChunkProcessor::run()
{
	Variant variant;
	try
	{
		const QByteArray tag = params_.tag.toLatin1() + '=';
		const QByteArray tag_swa = params_.tag_swa.toLatin1() + '=';
		QByteArray& output = job_.output;
		for (const QByteArray& line : std::as_const(job_.lines))
		{
			const QByteArrayView data = QByteArrayView(line).trimmed();
			if (data.isEmpty()) continue;
			if (line.startsWith('#'))
			{
				if (line.startsWith("#CHROM")) output += meta_.annotation_header_lines.join("");
				output += line;
				continue;
			}

			// Only parse the fixed columns. Sample data is copied unchanged.
			QByteArrayView parts[7];
			qsizetype info_start = 0;
			for (auto& part : parts)
			{
				const qsizetype tab = data.indexOf('\t', info_start);
				if (tab<0) THROW(FileParseException, "VCF with too few columns: " + line);
				part = data.sliced(info_start, tab-info_start);
				info_start = tab+1;
			}

			const Sequence ref = parts[3].toByteArray().toUpper();
			const Sequence alt = parts[4].toByteArray().toUpper();
			const int start = parts[1].toInt();
			variant = Variant(Chromosome(parts[0]), start, start+ref.size()-1, ref, alt);

			QByteArray annotations;
			// Skip multi-allelic, symbolic and non-standard alleles.
			if (variant.isValid() && MaxEntScan::onlyACGT(ref) && MaxEntScan::onlyACGT(alt) && (variant.isSNV() || params_.swa))
			{
				const auto transcripts = meta_.transcript_index.matchingIndices(variant.chr(), variant.start(), variant.end());
				if (variant.isSNV())
				{
					const QByteArray mes = runMES(variant, transcripts);
					if (!mes.isEmpty()) annotations = tag + mes;
				}
				if (params_.swa && !transcripts.isEmpty())
				{
					if (!annotations.isEmpty()) annotations += ';';
					annotations += tag_swa + runSWA(variant, transcripts);
				}
			}

			if (annotations.isEmpty())
			{
				output += data;
			}
			else
			{
				qsizetype info_end = data.indexOf('\t', info_start);
				if (info_end<0) info_end = data.size();
				const bool missing = data.sliced(info_start, info_end-info_start)==".";
				output += data.first(missing ? info_start : info_end);
				if (!missing) output += ';';
				output += annotations;
				output += data.sliced(info_end);
			}
			output += '\n';
		}
		job_.lines.clear();
		emit done(job_.index);
	}
	catch(Exception& e)
	{
		emit error(job_.index, e.message() + " while processing variant:" + variant.toString());
	}
}
