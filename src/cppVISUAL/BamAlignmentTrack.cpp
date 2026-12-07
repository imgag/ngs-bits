#include "BamAlignmentTrack.h"
#include "BamTrackDataManager.h"
#include "SharedData.h"

#include <QApplication>
#include <QPainter>
#include <QFontMetricsF>
#include <QMenu>
#include <cmath>
#include <utility>
#include "ChromosomeColors.h"

// #define DRAW_TRANSPARENT
// #define ENABLE_ANTIALIASING

// un comment this for FASTER processing (albeit at the cost of some quirky row assignments)
// #define CACHE_ROW_ASSIGNMENTS


//constants
static constexpr int ROW_HEIGHT = 12;
static constexpr int ROW_PADDING = 2;
static constexpr int SPACING_BELOW = 4;
static constexpr int MAX_QUALITY = 41;

BamAlignmentTrack::BamAlignmentTrack(QWidget* parent, QString file_path, QString name)
	: TrackWidget(parent, file_path, name, type())
{
	initializeSettings(&fast_settings_);
	connect(&settings_, &ParameterList::parameterChanged, this, [this]()
	{
		if (track_data_) track_data_->setVisibilityRange(fast_settings_.visibility_range);
		if (track_data_) track_data_->setColorCoverageByMethylation(fast_settings_.color_by == "methylation 5mC");
		if (track_data_ && isCurrentRegionValid())
		{
			makePairs();
			calculateRows();
		}
		updateGeometry();
		update();
	});
	updateFontCache();
}

QList<Parameter> BamAlignmentTrack::getParameters() const
{
	return {
		Parameter("view as pairs", "Connect read-pairs with a line.", ParameterType::BOOL, {}),
		Parameter("show all bases", "Display all bases, not only ones that are different from the reference base.", ParameterType::BOOL, {}),
		Parameter("show soft-clipped bases", "Display soft-clipped bases.", ParameterType::BOOL, {}),
		Parameter("show secondary alignments", "Display secondary alignments.", ParameterType::BOOL, {}),
		Parameter("min MQ", "Minimum mapping quality of displayed reads.", ParameterType::INT, {{ConstraintType::MIN, 0}, {ConstraintType::MAX, 255}}),
		Parameter("group by", "Group reads by different criteria.", ParameterType::STRING, {{ConstraintType::ALLOWED_VALUES, QByteArray("none\tphase\tmate chromosome\tpair orientation")}}),
		Parameter("color by", "Alignment coloring scheme. Methylation 5mC: red for high and blue for low MM/ML probabilities; unreported sites remain gray.", ParameterType::STRING, {{ConstraintType::ALLOWED_VALUES, QByteArray("none\tinsert size\tread strand\tmethylation 5mC")}}),
		Parameter("visibility range", "Maximum genomic region for which content is displayed (in bases).", ParameterType::INT, {{ConstraintType::MIN, 1}})
	};
}

QHash<QByteArray, QVariant> BamAlignmentTrack::getParameterDefaults() const
{
	return {{"visibility range", SharedData::settings().bam_max_visibility_region}, {"view as pairs", true}, {"show all bases", false}, {"show soft-clipped bases", false}, {"show secondary alignments", false}, {"min MQ", 0}, {"group by", QByteArray("none")}, {"color by", QByteArray("insert size")}};
}

BamAlignmentTrack::~BamAlignmentTrack()
{
}

BamAlignmentTrack* BamAlignmentTrack::createTrack(QWidget* parent, QString file_path, QString name)
{
	QSharedPointer<BamTrackData> data = BamTrackDataManager::getOrCreate(GenomeVisualizationWidget::fromWidget(parent), file_path);
	if (data)
	{
		if (name.isEmpty()) name = getDisplayNameFromFilePath(file_path, true) + " alignments";
		auto track = new BamAlignmentTrack(parent, file_path, name);
		track->setTrackData(data);
		return track;
	}

	else return nullptr;
}

void BamAlignmentTrack::setTrackData(QSharedPointer<BamTrackData> track_data)
{
	track_data_ = track_data;
	connect(track_data_.get(), SIGNAL(onDataUpdate()), this, SLOT(dataReady()));
	connect(track_data_.get(), SIGNAL(onFullLoad()), this, SLOT(fullLoad()));
	track_data_->bindVisibilityRange(settings_);
	track_data_->bindReadFilters(settings_);
	track_data_->setColorCoverageByMethylation(fast_settings_.color_by == "methylation 5mC");
	dataReady();
}

void BamAlignmentTrack::fullLoad()
{
	row_idxes_.clear();
	pair_row_idxes_.clear();
	row_stored_with_pair_.clear();

	row_idxes_.squeeze();
	pair_row_idxes_.squeeze();
	row_stored_with_pair_.squeeze();
}

bool BamAlignmentTrack::isCurrentRegionValid()
{
	const BedLine& region = viewer_->region();
	return region.isValid() && region.length() <= fast_settings_.visibility_range;
}

void BamAlignmentTrack::dataReady()
{
	if (isCurrentRegionValid())
	{
		makePairs();
		calculateRows();
	}
	else
	{
		num_rows_ = 1;
	}
	updateGeometry();
	update();
}

bool BamAlignmentTrack::isGroupingEnabled() const
{
	return fast_settings_.group_by != "none"
		&& (fast_settings_.group_by != "pair orientation" || (track_data_ && track_data_->isPairedEnd()));
}

void BamAlignmentTrack::calculateRows()
{
	read_groups_.clear();
	if (isGroupingEnabled())
	{
		calculateGroupedRows();
		return;
	}
	if (fast_settings_.view_as_pairs) calculateRowsPairMode();
	else calculateRowsNormalMode();
}

int BamAlignmentTrack::getAlignmentStart(const BamAlignmentWrapper& al) const
{
	if (fast_settings_.show_soft_clipped_bases) return al.startWithSoftClip();
	return al.start();
}

int BamAlignmentTrack::getAlignmentEnd(const BamAlignmentWrapper& al) const
{
	if (fast_settings_.show_soft_clipped_bases) return al.endWithSoftClip();
	return al.end();
}

bool BamAlignmentTrack::isAlignmentVisible(const BamAlignmentWrapper& alignment) const
{
	return alignment.mappingQuality() >= fast_settings_.min_mq && (fast_settings_.show_secondary_alignments || !alignment.isSecondaryAlignment());
}

void BamAlignmentTrack::calculateRowsNormalMode()
{
	const QVector<BamAlignmentWrapper>& alns = track_data_->getAlignments();

	row_packer_.clear(); // this keeps the row_packer small so insertions don't take a long time in the future

	#ifdef CACHE_ROW_ASSIGNMENTS

	QSet<int> restored;

	for (int i =0; i < alns.size(); ++i)
	{
		const BamAlignmentWrapper& w = alns[i];
		if (!isAlignmentVisible(w)) continue;
		const auto& aln_id = w.id;
		if (row_idxes_.contains(aln_id) && row_packer_.canRestore(row_idxes_[aln_id],
																  getAlignmentStart(w),
																  getAlignmentEnd(w)))
		{
			row_packer_.restore(row_idxes_[aln_id], getAlignmentStart(w) ,
								getAlignmentEnd(w), i);
			restored.insert(i);
		}
	}
	#else
	row_idxes_.clear();
	#endif

	for (int i =0; i < alns.size(); ++i)
	{
		if (!isAlignmentVisible(alns[i])) continue;
		#ifdef CACHE_ROW_ASSIGNMENTS
		if (restored.contains(i)) continue;
		#endif
		int row = row_packer_.insert(getAlignmentStart(alns[i]), getAlignmentEnd(alns[i]), i);
		row_idxes_[alns[i].id] = row;
	}

	// if (num_rows_ < row_packer_.rowCount()) num_rows_ = row_packer_.rowCount();
	num_rows_ = std::max(ROW_HEIGHT, row_packer_.rowCount());
}

void BamAlignmentTrack::calculateRowsPairMode()
{
	const QVector<BamAlignmentWrapper>& alns = track_data_->getAlignments();

	row_packer_.clear();
	// restore the ones we already have (only the pairs)
	#ifdef CACHE_ROW_ASSIGNMENTS

	QSet<int> restored;

	for (int i =0; i < read_pairs_.count(); ++i)
	{
		const auto& read_pair = read_pairs_[i];
		const auto& al = alns[read_pair.first];
		int row = pair_row_idxes_.value(al.id, -1);
		if (row != -1 && row_stored_with_pair_.value(al.id, false) &&
			row_packer_.canRestore(row, read_pair.start, read_pair.end))
		{
			row_packer_.restore(row, read_pair.start, read_pair.end, i);
			restored.insert(i);
		}
	}
	#endif

	// Insert new rows for pairs if necessary
	for (int i =0; i < read_pairs_.count(); ++i)
	{
		const ReadPair& read_pair = read_pairs_[i];
		const auto& al1 = alns[read_pair.first];

		#ifdef CACHE_ROW_ASSIGNMENTS
		if (restored.contains(i)) continue;
		#endif

		int row = row_packer_.insert(read_pair.start, read_pair.end, i);

		if (read_pair.first != -1) pair_row_idxes_[al1.id] = row;
		if (read_pair.second != -1)
		{
			pair_row_idxes_[al1.id] = row;
			row_stored_with_pair_[al1.id] = true;
		}
	}
	num_rows_ = std::max(1, row_packer_.rowCount());
}

void BamAlignmentTrack::calculateGroupedRows()
{
	const auto& alns = track_data_->getAlignments();
	row_packer_.clear();
	row_idxes_.clear();
	pair_row_idxes_.clear();
	row_stored_with_pair_.clear();

	const bool by_phase = fast_settings_.group_by == "phase";
	const bool by_orientation = fast_settings_.group_by == "pair orientation";
	QStringList labels = by_orientation ? QStringList{"RF", "FF", "RR", "FR"} : QStringList{"differing", "same"};
	const int count = fast_settings_.view_as_pairs ? read_pairs_.count() : alns.count();
	QVector<QByteArray> phases;
	QHash<QByteArray, int> phase_groups;
	if (by_phase)
	{
		phases.resize(count);
		QSet<QByteArray> phase_ids;
		for (int i = 0; i < count; ++i)
		{
			const auto& al = alns[fast_settings_.view_as_pairs ? read_pairs_[i].first : i];
			if (!isAlignmentVisible(al)) continue;
			QByteArray phase = al.phase();
			if (fast_settings_.view_as_pairs && read_pairs_[i].second != -1)
			{
				const auto& mate_phase = alns[read_pairs_[i].second].phase();
				// Use the assigned mate when the other is unassigned; conflicting mates are unassigned.
				if (phase.isEmpty()) phase = mate_phase;
				else if (!mate_phase.isEmpty() && mate_phase != phase) phase.clear();
			}
			phases[i] = phase;
			if (!phase.isEmpty()) phase_ids.insert(phase);
		}
		auto sorted_phases = phase_ids.values();
		std::sort(sorted_phases.begin(), sorted_phases.end(), [](const QByteArray& a, const QByteArray& b)
		{
			bool a_numeric = false, b_numeric = false;
			const qlonglong a_number = a.toLongLong(&a_numeric);
			const qlonglong b_number = b.toLongLong(&b_numeric);
			if (a_numeric != b_numeric) return a_numeric;
			if (a_numeric && a_number != b_number) return a_number < b_number;
			return a < b;
		});
		labels.clear();
		for (const auto& phase : sorted_phases)
		{
			phase_groups.insert(phase, labels.count());
			bool numeric = false;
			phase.toLongLong(&numeric);
			labels.append(numeric ? "phase " + QString::fromUtf8(phase) : QString::fromUtf8(phase));
		}
		phase_groups.insert(QByteArray(), labels.count());
		labels.append("unphased");
	}
	const Chromosome& chromosome = viewer_->region().chr();
	const auto differing_mate = [&chromosome](const BamAlignmentWrapper& alignment)
	{
		// Reads without a mate chromosome stay in the default (same) group.
		return alignment.mate_chr.isValid() && alignment.mate_chr != chromosome;
	};
	for (int group_index = 0; group_index < labels.count(); ++group_index)
	{
		RowPacker group;
		// Reserve a label row, plus a separator row between non-empty groups.
		const int offset = row_packer_.rowCount() == 0 ? 1 : row_packer_.rowCount() + 2;
		for (int i = 0; i < count; ++i)
		{
			const auto& al = alns[fast_settings_.view_as_pairs ? read_pairs_[i].first : i];
			if (!isAlignmentVisible(al)) continue;
			int read_group;
			if (by_phase)
			{
				read_group = phase_groups.value(phases[i]);
			}
			else if (by_orientation)
			{
				const int orientation = al.pairOrientation();
				read_group = orientation == 0 ? 3 : orientation - 1; // FR comes last.
			}
			else
			{
				bool differing = differing_mate(al);
				if (fast_settings_.view_as_pairs && read_pairs_[i].second != -1) differing |= differing_mate(alns[read_pairs_[i].second]);
				read_group = differing ? 0 : 1;
			}
			if (read_group != group_index) continue;
			const int start = fast_settings_.view_as_pairs ? read_pairs_[i].start : getAlignmentStart(al);
			const int end = fast_settings_.view_as_pairs ? read_pairs_[i].end : getAlignmentEnd(al);
			const int row = offset + group.insert(start, end, i);
			row_packer_.restore(row, start, end, i);
			if (fast_settings_.view_as_pairs)
			{
				pair_row_idxes_[al.id] = row;
				row_stored_with_pair_[al.id] = read_pairs_[i].second != -1;
			}
			else row_idxes_[al.id] = row;
		}
		if (group.rowCount() > 0) read_groups_.append({labels[group_index], offset});
	}
	num_rows_ = std::max(1, row_packer_.rowCount());
}

QSize BamAlignmentTrack::sizeHint() const
{
	return QSize(parentWidget() ? parentWidget()->width() : 200,
				 num_rows_ * (ROW_HEIGHT * ROW_PADDING) + SPACING_BELOW);
}

void BamAlignmentTrack::reloadTrack()
{
	BamTrackDataManager::reload(viewer_, file_path_);
}

void BamAlignmentTrack::paintEvent(QPaintEvent*)
{
	QPainter painter(this);

	#ifdef ENABLE_ANTIALIASING
	painter.setRenderHint(QPainter::Antialiasing);
	#endif

	painter.fillRect(rect(), Qt::white);
	drawLabel(painter);
	if (drawOverviewMessage(painter)) return;
	const BedLine& region = viewer_->region();
	if (region.length() > fast_settings_.visibility_range) drawZoomInText(painter);
	else
	{
		if (fast_settings_.view_as_pairs) drawPairMode(painter, region);
		else drawNormalMode(painter);
		if (isGroupingEnabled()) drawGroups(painter);
	}
}

void BamAlignmentTrack::drawGroups(QPainter& painter)
{
	painter.save();
	const Viewport viewport = getViewport();
	const QRectF plot(viewport.x0, 0, viewport.usable_width, height());
	painter.setClipRect(plot);
	QFont label_font = painter.font();
	label_font.setPixelSize(10);
	painter.setFont(label_font);
	const QFontMetrics metrics(label_font);
	const QPen separator(Qt::gray, 1, Qt::DashLine);
	for (int i = 0; i < read_groups_.count(); ++i)
	{
		const ReadGroup& group = read_groups_[i];
		const int y = (group.first_row - 1) * (ROW_HEIGHT + ROW_PADDING);
		if (i > 0)
		{
			painter.setPen(separator);
			painter.drawLine(QPointF(plot.left(), y - (ROW_HEIGHT + ROW_PADDING) / 2),
				QPointF(plot.right(), y - (ROW_HEIGHT + ROW_PADDING) / 2));
		}
		const QString& label = group.label;
		const QRectF box(plot.left(), y, metrics.horizontalAdvance(label) + 8, ROW_HEIGHT + ROW_PADDING - 1);
		painter.setPen(Qt::gray);
		painter.setBrush(Qt::white);
		painter.drawRect(box);
		painter.setPen(Qt::black);
		painter.drawText(box, Qt::AlignCenter, label);
	}
	painter.restore();
}

void BamAlignmentTrack::drawAlignmentAndMismatches(QPainter& painter, const BamAlignmentWrapper& al, int row_y)
{
	if (row_y < 0)
	{
		qDebug() << __FILE__ << __LINE__ << ": Bug: draw received negative row_y" << Qt::endl;
		return;
	}

	const BedLine& region = viewer_->region();

	if (getAlignmentEnd(al) < region.start() ||
		getAlignmentStart(al) > region.end()) return;

	drawAlignment(painter, al, row_y);
	if (fast_settings_.color_by == "methylation 5mC")
	{
		const Viewport viewport = getViewport();
		painter.save();
		painter.setClipRect(QRect(viewport.x0, row_y, viewport.usable_width, ROW_HEIGHT));
		for (const auto& call : al.methylation_5mc)
		{
			if (call.first < region.start() || call.first > region.end()) continue;
			const double probability = call.second / 255.0;
			const QColor color = probability >= 0.5
				? QColor(255, qRound(510 * (1 - probability)), qRound(510 * (1 - probability)))
				: QColor(qRound(510 * probability), qRound(510 * probability), 255);
			painter.fillRect(QRectF(viewport.genomePosToScreen(call.first), row_y,
				std::max(1.0f, viewport.pixels_per_base), ROW_HEIGHT), color);
		}
		painter.restore();
		drawInsertions(painter, al, row_y);
		return;
	}
	if (!fast_settings_.show_all_bases) drawMismatches(painter, al, row_y);
	drawAllBases(painter, al, row_y);
	drawInsertions(painter, al, row_y);
}

void BamAlignmentTrack::drawNormalMode(QPainter& painter)
{
	const QVector<BamAlignmentWrapper>& alns = track_data_->getAlignments();
	for (int i =0; i < alns.size(); ++i)
	{
		const BamAlignmentWrapper& al_w = alns[i];
		if (!isAlignmentVisible(al_w)) continue;
		int row_y = row_idxes_.value(alns[i].id, -1) * (ROW_HEIGHT + ROW_PADDING);
		drawAlignmentAndMismatches(painter, al_w, row_y);
	}
}

void BamAlignmentTrack::drawPairMode(QPainter& painter, const BedLine& region)
{
	const QVector<BamAlignmentWrapper>& alns = track_data_->getAlignments();
	const Viewport& viewport = getViewport();

	foreach (const ReadPair& read_pair, read_pairs_)
	{
		const int row_y = pair_row_idxes_.value(alns[read_pair.first].id, -1) * (ROW_HEIGHT + ROW_PADDING);
		if (read_pair.first != -1)
		{
			const BamAlignmentWrapper& al_w = alns[read_pair.first];
			drawAlignmentAndMismatches(painter, al_w, row_y);
		}

		if (read_pair.second != -1)
		{
			const BamAlignmentWrapper& al_w = alns[read_pair.second];
			drawAlignmentAndMismatches(painter, al_w, row_y);
		}

		//draw line
		if(read_pair.first != -1 && read_pair.second != -1)
		{
			const BamAlignmentWrapper& al1 = alns[read_pair.first];
			const BamAlignmentWrapper& al2 = alns[read_pair.second];

			int st = std::clamp(getAlignmentEnd(al1) + 1, region.start(), region.end() + 1);
			int en = std::clamp(getAlignmentStart(al2), region.start(), region.end() + 1);

			float p0 = viewport.genomePosToScreen(st);
			float p1 = viewport.genomePosToScreen(en);

			painter.setPen(Qt::gray);
			painter.setBrush(Qt::gray);

			painter.drawLine(p0, row_y + ROW_HEIGHT / 2.0f, p1, row_y + ROW_HEIGHT / 2.0f);
		}
	}
}

void BamAlignmentTrack::drawZoomInText(QPainter& painter)
{
	QFont font = painter.font();
	font.setPointSize(8);
	painter.setFont(font);
	QPen pen = painter.pen(); // store pen
	painter.setPen(Qt::black);
	painter.drawText(rect(), Qt::AlignHCenter, "Zoom In To See Aligments");
	painter.setPen(pen); // restore pen
}

QColor BamAlignmentTrack::strandColor(bool is_reversed)
{
	return is_reversed ? QColor(175, 175, 235, 200) : QColor(235, 175, 175, 200);
}

QColor BamAlignmentTrack::insertSizeColor(const BamAlignmentWrapper& al_w)
{
	Chromosome mate_chr = al_w.mate_chr;
	// Missing mates are unexpected in paired-end files, but normal for long reads.
	if (!al_w.isPaired() || !mate_chr.isValid()) return track_data_->isPairedEnd() ? QColor(0, 0, 0) : QColor(202, 202, 202, 150);
	if (!al_w.isMateMapped()) return QColor(202, 202, 202, 150);

	const BedLine& region = viewer_->region();
	if (mate_chr == region.chr())
	{
		InsertSizeStats i_stats = track_data_->getInsertSizeStats();
		int i_size = std::abs(al_w.insertSize());
		if (i_size > i_stats.insert_size_max) return QColor(200, 0, 0);
		if (i_size < i_stats.insert_size_min) return QColor(0, 0, 150);
		return QColor(202, 202, 202, 150); //gray
	}
	return ChromosomeColors::get(mate_chr.str());
}

QColor BamAlignmentTrack::getAlignmentColor(const BamAlignmentWrapper& al_w)
{
	//selected always takes priority
	if (!selected_name_.isEmpty() && al_w.name() == selected_name_) return QColor(255, 100, 0);

	if (fast_settings_.color_by == "read strand") return strandColor(al_w.isReverseStrand());

	else if (fast_settings_.color_by == "insert size") return insertSizeColor(al_w);

	return QColor(202, 202, 202, 150); //gray
}

void BamAlignmentTrack::drawAlignment(QPainter& painter, const BamAlignmentWrapper& al_w, int row_y)
{
	const BedLine& region = viewer_->region();
	Viewport viewport = getViewport();
	int last_x = -1.0f;

	QColor color = getAlignmentColor(al_w);
	const bool zero_mq = al_w.mappingQuality() == 0;
	if (zero_mq)
	{
		color = QColor((color.red() + 255) / 2, (color.green() + 255) / 2, (color.blue() + 255) / 2, color.alpha());
	}
	const QPen outline = zero_mq ? QPen(Qt::gray) : QPen(Qt::NoPen);

	// first pass for matches and deletions
	foreach (const auto& data, al_w.getEvents())
	{
		int st = std::max(data.genome_pos, region.start());
		int en = std::min(data.genome_pos + data.length - 1 , region.end() + 1);

		if (en <= region.start()) continue;

		int x_start = viewport.genomePosToScreen(st);
		int width = viewport.genomeWidthToScreen(en - st + 1);

		if (width < 0) continue;

		if (data.event == BamAlignmentWrapper::MATCH || (fast_settings_.show_soft_clipped_bases && data.event == BamAlignmentWrapper::SOFT_CLIP))
		{
			QRectF match_rect(x_start, row_y, width, ROW_HEIGHT);
			last_x = x_start + width;
			#ifdef DRAW_TRANSPARENT
			painter.setPen(zero_mq ? QPen(Qt::gray) : QPen(color));
			painter.setBrush(Qt::NoBrush);
			#else
			painter.setPen(outline);
			painter.setBrush(color);
			#endif
			painter.drawRect(match_rect);
		}

		else if (data.event == BamAlignmentWrapper::DELETION)
		{
			painter.setPen(Qt::blue);
			int mid = row_y + ROW_HEIGHT / 2;
			painter.drawLine(x_start, mid, x_start + width, mid);
			if (viewport.pixels_per_base >= cached_char_size_.width())
			{
				QRectF text_rect(x_start, row_y, width, ROW_HEIGHT);
				painter.setPen(Qt::darkCyan);
				painter.setFont(cached_font_);
				painter.drawText(text_rect, Qt::AlignCenter, QString::number(data.length));
			}
		}
	}

	//draw the arrows
	int st = std::max(getAlignmentStart(al_w), region.start());
	int en = std::min(getAlignmentEnd(al_w), region.end());
	int x_start = viewport.genomePosToScreen(st);
	int width = viewport.genomeWidthToScreen(en - st + 1);

	painter.setPen(outline);
	painter.setBrush(color);

	int mid = row_y + ROW_HEIGHT / 2;
	// int tri_w = std::max(1, ROW_HEIGHT / 2);

	int tri_w = std::clamp(ROW_HEIGHT / 2, 1, std::max(1, width / 15));

	if (!al_w.isReverseStrand() && last_x > 0)
	{
		QPolygon arrow;
		arrow << QPoint(last_x + tri_w, mid)
		<< QPoint(last_x, row_y)
		<< QPoint(last_x, row_y + ROW_HEIGHT);
		painter.drawPolygon(arrow);
	}
	else if (!viewport.isOutOfDrawRegion(x_start - tri_w))
	{
		QPolygon arrow;
		arrow << QPoint(x_start - tri_w, mid)
		<< QPoint(x_start, row_y)
		<< QPoint(x_start, row_y + ROW_HEIGHT);
		painter.drawPolygon(arrow);
	}

}

void BamAlignmentTrack::drawInsertions(QPainter& painter, const BamAlignmentWrapper& al, int row_y)
{
	const auto& region = viewer_->region();
	const Viewport viewport = getViewport();
	const bool show_length = viewport.pixels_per_base >= cached_char_size_.width();
	const QFontMetricsF metrics(cached_font_);
	painter.save();
	painter.setClipRect(QRect(viewport.x0, 0, std::max(0, viewport.usable_width), height()), Qt::IntersectClip);
	for (const auto& data : al.getEvents())
	{
		if (data.event != BamAlignmentWrapper::INSERTION) continue;
		//Insertions occupy a boundary before the next reference base, not a reference interval.
		if (data.genome_pos < region.start() || qint64(data.genome_pos) > qint64(region.end()) + 1) continue;
		const double center = viewport.genomePosToScreen(data.genome_pos);
		const QString length = QString::number(data.length);
		double marker_width = std::clamp(double(viewport.pixels_per_base) * 0.5, 1.0, 12.0);
		if (show_length) marker_width = std::max(marker_width, std::ceil(metrics.horizontalAdvance(length)) + 4);
		const QRectF marker(center - marker_width / 2, row_y, marker_width, ROW_HEIGHT);
		painter.fillRect(marker, QColor(140, 0, 200));
		if (show_length)
		{
			painter.setFont(cached_font_);
			painter.setPen(Qt::white);
			painter.drawText(marker, Qt::AlignCenter, length);
		}
	}
	painter.restore();
}

QColor BamAlignmentTrack::baseColor(QChar base)
{
	if (base=='A' || base=='a') return QColor(0, 150, 0);
	if (base=='C' || base=='c') return QColor(0, 0, 255);
	if (base=='G' || base=='g') return QColor(209, 113, 5);
	if (base=='T' || base=='t') return QColor(255, 0, 0);
	if (base=='N' || base=='n') return QColor(128, 128, 128);

	return Qt::black;
}

QSize BamAlignmentTrack::characterSize(QFont font)
{
	QFontMetrics fm(font);

	int w = -1;
	w = std::max(w, fm.boundingRect("A").width());
	w = std::max(w, fm.boundingRect("C").width());
	w = std::max(w, fm.boundingRect("G").width());
	w = std::max(w, fm.boundingRect("T").width());
	w = std::max(w, fm.boundingRect("N").width());

	int h = -1;
	h = std::max(h, fm.boundingRect("C").height());
	h = std::max(h, fm.boundingRect("A").height());
	h = std::max(h, fm.boundingRect("G").height());
	h = std::max(h, fm.boundingRect("T").height());
	h = std::max(h, fm.boundingRect("N").height());

	return QSize(w, h);
}

void BamAlignmentTrack::updateFontCache()
{
	QFont font;
	font.setPixelSize(ROW_HEIGHT);
	font.setBold(true);

	cached_font_ = font;
	cached_char_size_ = characterSize(font);
}

void BamAlignmentTrack::drawBase(QPainter& painter, const Viewport& viewport, int genome_pos, char base, int qual, int row_y)
{
	int x_start = viewport.genomePosToScreen(genome_pos);
	int end_x = viewport.genomePosToScreen(genome_pos + 1);

	if (viewport.isOutOfDrawRegion(x_start) || viewport.isOutOfDrawRegion(end_x)) return;

	int dX = std::max(1, end_x - x_start);

	QColor color = baseColor(base);
	color = QColor(color.red(), color.green(), color.blue(), ((float)qual/MAX_QUALITY)*255);

	if (viewport.pixels_per_base >= cached_char_size_.width())
	{
		painter.setFont(cached_font_);
		QRectF text_rect(x_start, row_y - 2, dX, ROW_HEIGHT + 2);
		painter.setPen(color);
		painter.drawText(text_rect, Qt::AlignHCenter, QString(base).toUpper());
	}
	else
	{
		painter.setPen(Qt::NoPen);
		painter.setBrush(color);
		QRectF rect(x_start, row_y, dX, ROW_HEIGHT);
		painter.drawRect(rect);
	}
}

void BamAlignmentTrack::drawMismatches(QPainter& painter, const BamAlignmentWrapper& al, int row_y)
{
	Viewport viewport = getViewport();

	const auto& mismatches = al.getMismatches();
	foreach (const auto& mismatch_data, mismatches)
	{
		drawBase(painter, viewport, mismatch_data.genomic_pos, mismatch_data.base, mismatch_data.quality, row_y);
	}
}

void BamAlignmentTrack::drawAllBases(QPainter& painter, const BamAlignmentWrapper& al, int row_y)
{
	const Viewport& viewport = getViewport();
	foreach (const auto& event_data, al.getEvents())
	{
		if ((fast_settings_.show_all_bases && event_data.event == BamAlignmentWrapper::MATCH) ||
			(fast_settings_.show_soft_clipped_bases && event_data.event == BamAlignmentWrapper::SOFT_CLIP))
		{
			for (int i =0; i < event_data.length; ++i)
			{	if (i >= event_data.bases.length() || i >= event_data.qualities.length())
				{
					qDebug() << __FILE__ << __LINE__ << "Bug: data.length does not match bases or qualities length";
					continue;
				}
				drawBase(painter, viewport, event_data.genome_pos + i, event_data.bases[i], event_data.qualities[i], row_y);
			}
		}
	}
}

void BamAlignmentTrack::makePairs()
{
	read_pairs_.clear();

	QHash<QString, int> pending;

	const auto& alns = track_data_->getAlignments();

	for (int i =0; i < alns.count(); ++i)
	{
		const BamAlignmentWrapper& al = alns[i];
		if (!isAlignmentVisible(al)) continue;
		QString name = al.name();
		const bool primary = !al.isSecondaryAlignment() && !al.isSupplementaryAlignment();
		if (primary && pending.contains(name))
		{
			int j = pending.take(name);

			read_pairs_[j].second = i;
			read_pairs_[j].start = std::min(read_pairs_[j].start, getAlignmentStart(al));
			read_pairs_[j].end = std::max(read_pairs_[j].end, getAlignmentEnd(al));
		}
		else
		{
			ReadPair p;
			p.first = i;
			p.second = -1;
			p.start = getAlignmentStart(al);
			p.end = getAlignmentEnd(al);
			//Secondary and supplementary mappings remain separate from the primary read pair.
			if (primary) pending[name] = read_pairs_.count();
			read_pairs_.append(p);
		}
	}
}

void BamAlignmentTrack::addAlignmentOptionsToCtxtMenu(QMenu& context_menu, const QPoint& local_pos)
{
	int aln_idx = getAlnIndexFromLocalPos(local_pos);
	// add go_to_mate action, select/deselect action
	if (aln_idx != -1)
	{
		QMenu& menu = *context_menu.addMenu("Read");
		QAction* go_to_mate_action = menu.addAction("Go to mate");
		const auto& alns = track_data_->getAlignments();

		Chromosome mate_chr;
		int mate_start;

		if (fast_settings_.view_as_pairs)
		{
			// check which pair was clicked
			const ReadPair& rp = read_pairs_[aln_idx];
			aln_idx = rp.first;
			mate_chr = alns[aln_idx].mate_chr;
			mate_start = alns[aln_idx].mateStart();

			// if the other part in the pair does not exist, only the first one was picked

			if (rp.second > 0)
			{
				// check if rp.second was clicked
				const BamAlignmentWrapper& aln = alns[rp.second];
				const Viewport& viewport = getViewport();
				int g_pos = viewport.screenXToGenomePos(local_pos.x());
				if (g_pos >= aln.start() && g_pos <= aln.end())
				{
					//set mate_chr, mate_start to rp.first's corresponding properties
					mate_chr = aln.mate_chr;
					mate_start = aln.mateStart();
				}
			}
		}
		else //non-pair mode
		{
			mate_chr = alns[aln_idx].mate_chr;
			mate_start = alns[aln_idx].mateStart();
		}

		go_to_mate_action->setEnabled(mate_chr.isValid());

		if (mate_chr.isValid())
		{
			connect(go_to_mate_action, &QAction::triggered, this, [this, mate_chr, mate_start](){
				viewer_->setRegion(mate_chr, mate_start - 100, mate_start + 100);
			});
		}

		QString name = alns[aln_idx].name();
		bool deselect = (!selected_name_.isEmpty() && name == selected_name_);
		QAction* select_action = menu.addAction(deselect ? "Deselect" : "Select");
		connect(select_action, &QAction::triggered, this, [this, deselect, name](){
			if (deselect) selected_name_ = "";
			else selected_name_ = name;
			update();
		});
	}
}


void BamAlignmentTrack::populateContextMenu(QMenu& menu, const QPoint& local_pos)
{
	if (isCurrentRegionValid())
	{
		addAlignmentOptionsToCtxtMenu(menu, local_pos);
	}
	TrackWidget::populateContextMenu(menu, local_pos);
}

void BamAlignmentTrack::mousePressEvent(QMouseEvent* event)
{
	mouse_press_pos_ = event->pos();
	TrackWidget::mousePressEvent(event);
}

int BamAlignmentTrack::getAlnIndexFromLocalPos(QPoint local_pos)
{
	const Viewport& viewport = getViewport();
	int y = local_pos.y();
	int row = y / (ROW_HEIGHT + ROW_PADDING);

	int x = local_pos.x();
	if (viewport.isOutOfDrawRegion(x)) return -1;

	int genome_pos = viewport.screenXToGenomePos(x);
	int aln_idx = row_packer_.find(row, genome_pos);
	return aln_idx;
}

QString BamAlignmentTrack::getBamAlignmentText(const BamAlignmentWrapper& al_w, int genome_pos)
{
	// Using simple HTML tags for layout and styling
	QString text = QString("Name: %1<br/>"
						   "Region: %2:%3-%4 @ MQ %5<br/>"
						   "Strand: %6<br/>")
					   .arg(al_w.name())
					   .arg(al_w.chr.strNormalized(true))
					   .arg(al_w.start())
					   .arg(al_w.end())
					   .arg(al_w.mappingQuality())
					   .arg(al_w.isReverseStrand() ? "Reverse" : "Forward");
	QStringList cigar_lines;
	for (qsizetype offset = 0; offset < al_w.cigar().size(); offset += 200)
	{
		cigar_lines.append(QString::fromUtf8(al_w.cigar().mid(offset, 200)));
	}
	text += QString("CIGAR: %1<br/>").arg(cigar_lines.join("<br/>"));
	QStringList alignment_types;
	if (al_w.isSecondaryAlignment()) alignment_types.append("secondary");
	if (al_w.isSupplementaryAlignment()) alignment_types.append("supplementary");
	if (!alignment_types.isEmpty()) text += "Alignment type: " + alignment_types.join(", ") + "<br/>";

	if (genome_pos < getAlignmentStart(al_w) || genome_pos > getAlignmentEnd(al_w))
	{
		return text;
	}

	//mate info
	if (al_w.isPaired())
	{
		text += "<br>";
		text += QString("Mate is mapped = %1<br/>").arg(al_w.isMateMapped() ? "yes" : "no");
		text += QString("Mate start = %1:%2<br/>").arg(al_w.mate_chr.str(), QString::number(al_w.mateStart()));
		text += QString("Insert size = %1<br/>").arg(al_w.insertSize());
	}

	// base info
	text += "<br>";
	foreach (const auto& event_data, al_w.getEvents())
	{
		// in the region defined by the cigar event
		if (genome_pos >= event_data.genome_pos && genome_pos < event_data.genome_pos + event_data.length)
		{
			if (event_data.event == BamAlignmentWrapper::MATCH)
			{
				char base = event_data.bases[genome_pos - event_data.genome_pos];
				int qual = event_data.qualities[genome_pos - event_data.genome_pos];

				text += QString("Base: <span style='color:green;'>%1</span> @ QV %2<br/>")
							.arg(QString(base).toUpper(), QString::number(qual));
			}
			else if (event_data.event == BamAlignmentWrapper::SOFT_CLIP)
			{
				char base = event_data.bases[genome_pos - event_data.genome_pos];
				int qual = event_data.qualities[genome_pos - event_data.genome_pos];

				text += QString("Soft Clip Base: <span style='color:orange;'>%1</span> @ QV %2<br/>")
							.arg(QString(base).toUpper(), QString::number(qual));
			}
			else if (event_data.event == BamAlignmentWrapper::INSERTION && genome_pos == event_data.genome_pos)
			{
				text += QString("Insertion: <span style='color:blue;'>%1</span><br/>")
				.arg(event_data.bases.toUpper());
			}
			else if (event_data.event == BamAlignmentWrapper::DELETION)
			{
				text += QString("Deletion: <span style='color:red;'>%1 bp</span><br/>")
				.arg(event_data.length);
			}
		}
	}
	return text;
}

void BamAlignmentTrack::handlePopupRequest(QPoint local_pos, QPointF global_pos)
{
	const Viewport& viewport = getViewport();
	int y = local_pos.y();
	int row = y / (ROW_HEIGHT + ROW_PADDING);

	int x = local_pos.x();
	if (viewport.isOutOfDrawRegion(x)) return;

	int genome_pos = viewport.screenXToGenomePos(x);
	int aln_idx = row_packer_.find(row, genome_pos);

	const auto& alns = track_data_->getAlignments();

	if (aln_idx != -1 && !alns.empty())
	{
		QString info;
		if (fast_settings_.view_as_pairs)
		{
			const ReadPair& rp = read_pairs_[aln_idx];
			int first = rp.first;
			int second = rp.second;
			const auto contains_position = [this, genome_pos](const BamAlignmentWrapper& read)
			{
				return genome_pos >= getAlignmentStart(read) && genome_pos <= getAlignmentEnd(read);
			};
			//Keep pair order when both reads overlap the click; otherwise show the clicked read first.
			if (second != -1 && contains_position(alns[second]) && (first == -1 || !contains_position(alns[first])))
			{
				std::swap(first, second);
			}
			if (first != -1) info += getBamAlignmentText(alns[first], genome_pos);
			if (second != -1) info += "<hr>" + getBamAlignmentText(alns[second], genome_pos);
		}
		else
		{
			info = getBamAlignmentText(alns[aln_idx], genome_pos);
		}
		showInfoPopup(global_pos, info);
	}
}

void BamAlignmentTrack::mouseReleaseEvent(QMouseEvent* event)
{
	if (event->button() != Qt::LeftButton)
	{
		TrackWidget::mouseReleaseEvent(event);
		return;
	}

	bool dragging = (event->pos() - mouse_press_pos_).manhattanLength() >= QApplication::startDragDistance();

	if (!dragging && isCurrentRegionValid())
	{
		handlePopupRequest(event->pos(), event->globalPosition());
	}

	TrackWidget::mouseReleaseEvent(event);
}
