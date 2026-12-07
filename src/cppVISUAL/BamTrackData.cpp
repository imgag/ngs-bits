#include "BamTrackData.h"
#include <QScopedValueRollback>
#include "FileLoader.h"

#include <GenomeVisualizationWidget.h>
#include <QtConcurrent/QtConcurrent>

constexpr int REF_OVERHANG = 500; // max

AlignmentKey AlignmentKey::makeKey(const BamAlignment& al)
{
	QByteArray cigar = al.cigarDataAsString();

	uint64_t h1 = qHash(al.name());
	h1 ^= ((uint64_t)al.start() << 1);
	h1 ^= ((uint64_t)al.isReverseStrand() << 32);
	h1 ^= ((uint64_t)al.isSecondaryAlignment() << 33);
	h1 ^= ((uint64_t)al.isSupplementaryAlignment() << 34);

	uint64_t h2 = qHashBits(cigar.data(), cigar.size());

	return {h1, h2};
}

void BamTrackData::bindVisibilityRange(ParameterList& parameters)
{
	parameters.setInt("visibility range", visibility_range_);
	connect(this, &BamTrackData::visibilityRangeChanged, &parameters, [&parameters](int range)
	{
		parameters.setInt("visibility range", range);
	});
}

void BamTrackData::setVisibilityRange(int range)
{
	if (range < 1) THROW(ArgumentException, "BAM visibility range must be positive.");
	if (range == visibility_range_) return;
	visibility_range_ = range;
	// Refresh data before the other tracks recalculate using the new range.
	if (bam_reader_) updateRegion();
	emit visibilityRangeChanged(range);
}

void BamTrackData::bindReadFilters(ParameterList& parameters)
{
	const auto apply_filter = [&parameters](const QByteArray& name, const QVariant& value)
	{
		if (name == "min MQ") parameters.setInt(name, value.toInt());
		else parameters.setBool(name, value.toBool());
	};
	for (auto it = read_filters_.cbegin(); it != read_filters_.cend(); ++it) apply_filter(it.key(), it.value());
	connect(this, &BamTrackData::readFilterChanged, &parameters, apply_filter);
	connect(&parameters, &ParameterList::parameterChanged, this, [this, &parameters]()
	{
		if (syncing_read_filters_) return;
		QScopedValueRollback<bool> guard(syncing_read_filters_, true);
		for (auto it = read_filters_.begin(); it != read_filters_.end(); ++it)
		{
			const QVariant value = parameters.parameter(it.key()).value();
			if (value == it.value()) continue;
			it.value() = value;
			emit readFilterChanged(it.key(), value);
		}
	});
}

void BamTrackData::updateRegion()
{
	if (!viewer_) return;
	if (!bam_reader_)
	{
		qWarning() << "Bam Reader is not set For BamTrackData" << Qt::endl;
		return;
	}

	const int max_len = visibility_range_;
	const BedLine& region = viewer_->region();

	if (!region.isValid())
	{
		return_empty_ = true;
		emit onDataUpdate();
		return;
	}

	if (region.length() > max_len)
	{
		bam_reader_->setRegion(region.chr(), 0, 0);
		return_empty_ = true;
		emit onDataUpdate();
		return;
	}

	return_empty_ = false;

	int new_start = region.start();
	int new_end = region.end();
	int old_start = loaded_region_.start();
	int old_end = loaded_region_.end();

	if (!loaded_region_.isValid() || region.chr() != loaded_region_.chr()) // chr mismatch
	{
		fullLoad(region);
		return;
	}

	else if (new_start >= old_start && new_end <= old_end) // already loaded
	{
		emit onDataUpdate();
		return;
	}

	else if (new_end < old_start || new_start > old_end) // completely outside of bounds
	{
		fullLoad(region);
		return;
	}
	else // left/right shift or size increase
	{
		is_loading_ = true;

		int padding = region.length() / 3;

		int p_start = std::max(1, new_start - padding);
		int p_end = new_end + padding;

		pruneAlignments(p_start, p_end); // remove out of bound alignments

		// Start with a viewport-sized cache; fetchRegion extends it for longer alignments.
		int ref_fetch_start = std::max(1, p_start - REF_OVERHANG);
		int ref_fetch_end   = std::min(p_end + REF_OVERHANG, SharedData::genome().lengthOf(region.chr()));
		ref_seq_ = SharedData::genome().seq(
			region.chr(),
			ref_fetch_start,
			ref_fetch_end - ref_fetch_start + 1
			);

		ref_start_ = ref_fetch_start;

		// load left alignments seperately and add them at the start of alignments_
		// so that the alignments_ vector remains sorted

		QVector<BamAlignmentWrapper> left_aligns;

		if (p_start < old_start) fetchRegion({loaded_region_.chr(), p_start, old_start}, &left_aligns);
		if (p_end > old_end) fetchRegion({loaded_region_.chr(), old_end, p_end});

		if (!left_aligns.empty())
		{
			left_aligns += std::move(alignments_);
			alignments_ = std::move(left_aligns);
		}

		loaded_region_.setStart(p_start);
		loaded_region_.setEnd(p_end);
		is_loading_ = false;

		emit onDataUpdate();
		return;
	}
}

void BamTrackData::fullLoad(const BedLine& region)
{
	emit onFullLoad();
	is_loading_ = true;
	int padding = region.length() / 3;
	int p_start = std::max(0, region.start() - padding);
	int p_end = region.end() + padding;

	alignments_.clear();
	loaded_ids_.clear();
	alignments_.squeeze();
	loaded_ids_.squeeze();

	int ref_fetch_start = std::max(1, p_start - REF_OVERHANG);
	int ref_fetch_end   = std::min(p_end + REF_OVERHANG, SharedData::genome().lengthOf(region.chr()));

	ref_seq_ = SharedData::genome().seq(
		region.chr(),
		ref_fetch_start,
		ref_fetch_end - ref_fetch_start + 1
		);

	ref_start_ = ref_fetch_start;

	BedLine region_to_fetch(region.chr(), p_start, p_end);

	fetchRegion(region_to_fetch);

	loaded_region_.setChr(region.chr());
	loaded_region_.setStart(p_start);
	loaded_region_.setEnd(p_end);

	is_loading_ = false;

	emit onDataUpdate();
}

void BamTrackData::fetchRegion(const BedLine& region, QVector<BamAlignmentWrapper>* dest)
{
	bam_reader_->setRegion(region.chr(), region.start(), region.end());
	const auto& genome = SharedData::genome();
	const int chromosome_end = genome.lengthOf(region.chr());

	BamAlignment al;
	while (bam_reader_->getNextAlignment(al))
	{
		if (al.isUnmapped() || al.isDuplicate()) continue;

		BamAlignmentWrapper wrapped_alignment(al);
		if (loaded_ids_.contains(wrapped_alignment.id)) continue;
		wrapped_alignment.chr = bam_reader_->chromosome(al.chromosomeID());
		// A negative mate chromosome ID means that no mate location is available.
		if (al.mateChrosomeID() >= 0)
		{
			try
			{
				wrapped_alignment.mate_chr = bam_reader_->chromosome(al.mateChrosomeID());
			}
			catch (const ArgumentException& e)
			{
				if (!invalid_mate_warning_shown_)
				{
					qWarning().noquote() << "Invalid mate chromosome in" << file_path_ << ":" << e.message();
					invalid_mate_warning_shown_ = true;
				}
			}
		}
		loaded_ids_.insert(wrapped_alignment.id);

		// Cache reference bases for the entire alignment, including long reads outside the viewport.
		if (al.start() < ref_start_)
		{
			ref_seq_.prepend(genome.seq(region.chr(), al.start(), ref_start_ - al.start()));
			ref_start_ = al.start();
		}
		const int ref_end = ref_start_ + ref_seq_.length() - 1;
		const int alignment_end = std::min(al.end(), chromosome_end);
		if (alignment_end > ref_end)
		{
			ref_seq_.append(genome.seq(region.chr(), ref_end + 1, alignment_end - ref_end));
		}
		wrapped_alignment.storeCigarData(al, ref_seq_, ref_start_);

		if (!wrapped_alignment.isValid()) continue; // has st/en < -1

		if (dest) dest->push_back(std::move(wrapped_alignment));
		else alignments_.push_back(std::move(wrapped_alignment));
	}
	computeInsertSizeStats();
}

void BamTrackData::pruneAlignments(int keep_start, int keep_end)
{
	auto it = std::remove_if(
		alignments_.begin(),
		alignments_.end(),
		[&](const BamAlignmentWrapper& al)
		{
			bool remove =
				al.start() > keep_end ||
				al.end() < keep_start;

			// also remove the id from loaded_ids_
			if (remove) loaded_ids_.remove(al.id);

			return remove;
		});

	alignments_.erase(it, alignments_.end());
}

void BamTrackData::computeInsertSizeStats()
{
	QVector<int> sizes;
	sizes.reserve(alignments_.size());
	foreach (const auto& aln, alignments_)
	{
		if (aln.isReverseStrand() || aln.isSecondaryAlignment()) continue;
		int tlen = std::abs(aln.insertSize());
		if (tlen > 0 && tlen < 10000) sizes << tlen;
	}

	if (sizes.size() < 10)
	{
		insert_size_stats_.insert_size_min =0;
		insert_size_stats_.insert_size_max =1000;
		return;
	}

	std::sort(sizes.begin(), sizes.end());
	int n = sizes.size();
	const GlobalSettings& settings = SharedData::settings();
	insert_size_stats_.insert_size_min = sizes[std::min(n - 1, (int)(n * settings.bam_insert_size_lower_percentile))];
	insert_size_stats_.insert_size_max = sizes[std::min(n - 1, (int)(n * settings.bam_insert_size_upper_percentile))];
}

void BamAlignmentWrapper::storeCigarData(const BamAlignment& alignment, const Sequence& ref_seq, int ref_start)
{
	events.clear();
	mismatches.clear();
	methylation_5mc.clear();
	const auto methylation = alignment.methylation5mC();
	int methylation_index = 0;

	int read_pos =0;
	int genome_pos = alignment.start();

	CigarData cigar = alignment.cigarData();

	events.reserve(cigar.size());

	for (uint32_t i =0; i < cigar.size(); ++i)
	{
		EventData c_data;
		uint32_t op = cigar.opType(i);
		uint32_t len = cigar.opLength(i);

		c_data.length = len;
		c_data.genome_pos = genome_pos;

		switch (op)
		{
			case BAM_CMATCH:
			case BAM_CEQUAL:
			case BAM_CDIFF:
				c_data.event = MATCH;
				break;
			case BAM_CINS:
				c_data.event = INSERTION;
				break;
			case BAM_CDEL:
				c_data.event = DELETION;
				genome_pos += len;
				break;
			case BAM_CSOFT_CLIP:
				c_data.event = SOFT_CLIP;
				break;
			case BAM_CREF_SKIP:
				genome_pos += len;
				continue;
			case BAM_CHARD_CLIP:
				continue;
			default:
				THROW(ProgrammingException, "Unhandled CIGAR OP " + QString::number(op));
				continue;
		}
		if (c_data.event == MATCH)
		{
			for (uint32_t j =0; j < len; ++j)
			{
				char base = alignment.base(read_pos) | 32;
				int qual = alignment.quality(read_pos);
				while (methylation_index < methylation.size() && methylation[methylation_index].first < read_pos) ++methylation_index;
				while (methylation_index < methylation.size() && methylation[methylation_index].first == read_pos)
				{
					methylation_5mc.append({genome_pos, methylation[methylation_index].second});
					++methylation_index;
				}
				c_data.bases.push_back(base);
				c_data.qualities << qual;
				int idx = genome_pos - ref_start;
				if (idx >= 0 && idx < ref_seq.length())
				{
					char ref = ref_seq[idx] | 32;
					// mismatches are stored seperatly so the draw function is more optimized
					// otherwise for each draw all bases would need to be checked
					if (ref != base) mismatches.push_back({genome_pos, base, qual});
				}
				else
				{
					qWarning() << "Reference sequence too short for alignment" << alignment.name() << genome_pos << ref_start << ref_seq.length();
				}
				++genome_pos;
				++read_pos;
			}
		}
		else if (c_data.event == INSERTION || c_data.event == SOFT_CLIP)
		{
			for (uint32_t j =0; j < len; ++j)
			{
				char base = alignment.base(read_pos) | 32;
				int qual = alignment.quality(read_pos);
				c_data.bases.append(base);
				c_data.qualities << qual;
				++read_pos;
			}
		}

		if (c_data.event == SOFT_CLIP)
		{
			// qDebug() << genome_pos << ' ' << len << ' ' << start() << ' ' << end() << Qt::endl;
			if (genome_pos == alignment.start())
			{
				c_data.genome_pos = genome_pos - len;
				st_with_soft_clip_ = std::min(st_with_soft_clip_, c_data.genome_pos);
			}
			else if (genome_pos == alignment.end() + 1)// at the end
			{
				en_with_soft_clip_ = std::max(en_with_soft_clip_, (int)(genome_pos + len - 1));
			}
			else
			{
				qDebug() << "DATA BUG: SOFTCLIP NOT AT END OR START" << genome_pos << " " << end() << Qt::endl;
			}
		}
		events << c_data;
	}
}

void BamTrackData::reload()
{
	if (is_loading_) return;
	is_loading_ = true;

	QSharedPointer<BamReader> reader = FileLoader::loadBamFile(file_path_);
	if (reader) setBamReader(reader);

	is_loading_ = false;
}
