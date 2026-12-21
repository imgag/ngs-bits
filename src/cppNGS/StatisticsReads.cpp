#include "StatisticsReads.h"
#include "LinePlot.h"
#include "Helper.h"
#include "BarPlot.h"
#include <QSemaphore>
#include <QThreadPool>
#include <cstring>
#include <exception>
#include <memory>
#include <vector>


StatisticsReads::StatisticsReads(bool single_end)
	: single_end_(single_end)
	, c_forward_(0)
	, c_reverse_(0)
	, read_lengths_()
    , bases_sequenced_(0)
	, c_read_q20_(0.0)
	, c_base_q20_(0.0)
	, c_base_q30_(0.0)
	, pileups_()
	, qualities1_()
	, qualities2_()
	, qscore_dist_r1(0, 60, 1)
	, qscore_dist_r2(0, 60, 1)
	, base_qualities_(100)
	, read_qualities_(100)
{
}

void StatisticsReads::update(const FastqEntry& entry, ReadDirection direction)
{
	//update read counts
	if (direction==FORWARD)
	{
		++c_forward_;
	}
	else
	{
		++c_reverse_;
	}

	//check number of cycles
    int cycles = entry.bases.size();
    bases_sequenced_ += cycles;
	read_lengths_[cycles]++;
	if (cycles>pileups_.size())
	{
		pileups_.resize(cycles);
		qualities1_.resize(cycles);
		qualities2_.resize(cycles);
	}

	//create pileups
	for (int i=0; i<cycles; ++i) pileups_[i].inc(entry.bases[i]);

	//handle qualities
	double q_sum = 0.0;
	for (int i=0; i<cycles; ++i)
	{
		int q = entry.quality(i);
		q_sum += q;
		if (q>=20.0) ++c_base_q20_;
		if (q>=30.0) ++c_base_q30_;
		if (q >= base_qualities_.size()) THROW(ArgumentException, "Base quality > " + QByteArray::number(base_qualities_.size()) + " (" + QByteArray::number(q) + "). This should not happen!");
		base_qualities_[q]++;
		if (direction==FORWARD)
		{
			qualities1_[i] += q;
		}
		else
		{
			qualities2_[i] += q;
		}
	}
	double mean_qscore = q_sum/cycles;
	if (BasicStatistics::isValidFloat(mean_qscore))
	{
		read_qualities_[std::round(mean_qscore)]++;

		if (direction==FORWARD) qscore_dist_r1.inc(mean_qscore, true);
		else qscore_dist_r2.inc(mean_qscore, true);

		if (mean_qscore>=20.0) ++c_read_q20_;
	}
}

void StatisticsReads::update(const BamAlignment& al)
{
	// ignore supplement and secondary reads
	if (al.isSupplementaryAlignment() || al.isSecondaryAlignment()) return;
	updateBamData(al.length(), al.baseData(), al.qualityData(), al.isRead1());
}

void StatisticsReads::updateBamData(int cycles, const uint8_t* bases, const uint8_t* qualities, bool is_read1)
{
	//update read counts
	bool is_forward;
	if(single_end_)
	{
		is_forward = true;
		++c_forward_;
	}
	else
	{
		is_forward = is_read1;
		if (is_forward)
		{
			++c_forward_;
		}
		else
		{
			++c_reverse_;
		}
	}


	//check number of cycles
	bases_sequenced_ += cycles;
	read_lengths_[cycles]++;
	if (cycles>pileups_.size())
	{
		pileups_.resize(cycles);
		qualities1_.resize(cycles);
		qualities2_.resize(cycles);
	}
	
	//Access the alignment and detach the accumulators once per read, not once per base.
	//Keep these pointers local: resizing the vectors for the next read can invalidate them.
	Pileup* pileups = pileups_.data();
	for (int i=0; i<cycles; ++i)
	{
		int base = bam_seqi(bases, i);
		
		if (base==1) pileups[i].incA();
		else if (base==2) pileups[i].incC();
		else if (base==4) pileups[i].incG();
		else if (base==8) pileups[i].incT();
		else if (base==15) pileups[i].incN();
		else THROW(ProgrammingException, "Unknown base '" + QString::number(base) + "' in StatisticsReads::update!");
	}

	//handle qualities
	long long* base_qualities = base_qualities_.data();
	const int quality_count = base_qualities_.size();
	double* cycle_qualities = is_forward ? qualities1_.data() : qualities2_.data();
	double q_sum = 0.0;
	for (int i=0; i<cycles; ++i)
	{
		int q = qualities[i];
		q_sum += q;
		if (q>=20.0) ++c_base_q20_;
		if (q>=30.0) ++c_base_q30_;
		if (q >= quality_count) THROW(ArgumentException, "Base quality > " + QByteArray::number(quality_count) + " (" + QByteArray::number(q) + "). This should not happen!");
		base_qualities[q]++;
		cycle_qualities[i] += q;
	}
	double mean_qscore = q_sum/cycles;
	if (mean_qscore == mean_qscore) read_qualities_[std::round(mean_qscore)]++; //skip nan q score
	if (is_forward) qscore_dist_r1.inc(mean_qscore, true);
	else qscore_dist_r2.inc(mean_qscore, true);
	if (mean_qscore>=20.0) ++c_read_q20_;
}

void StatisticsReads::merge(const StatisticsReads& other)
{
	c_forward_ += other.c_forward_;
	c_reverse_ += other.c_reverse_;
	bases_sequenced_ += other.bases_sequenced_;
	c_read_q20_ += other.c_read_q20_;
	c_base_q20_ += other.c_base_q20_;
	c_base_q30_ += other.c_base_q30_;
	for (auto it=other.read_lengths_.cbegin(); it!=other.read_lengths_.cend(); ++it) read_lengths_[it.key()] += it.value();
	if (pileups_.size()<other.pileups_.size())
	{
		pileups_.resize(other.pileups_.size());
		qualities1_.resize(other.pileups_.size());
		qualities2_.resize(other.pileups_.size());
	}
	for (int i=0; i<other.pileups_.size(); ++i)
	{
		pileups_[i].addCounts(other.pileups_[i]);
		qualities1_[i] += other.qualities1_[i];
		qualities2_[i] += other.qualities2_[i];
	}
	for (int i=0; i<base_qualities_.size(); ++i) base_qualities_[i] += other.base_qualities_[i];
	for (int i=0; i<read_qualities_.size(); ++i) read_qualities_[i] += other.read_qualities_[i];
	auto merge_histogram = [](Histogram& target, const Histogram& source)
	{
		QVector<double> bins(target.binCount());
		long long sum = 0;
		for (int i=0; i<bins.size(); ++i)
		{
			bins[i] = target.binValue(i) + source.binValue(i);
			sum += bins[i];
		}
		target.setBins(bins);
		target.setBinSum(sum);
	};
	merge_histogram(qscore_dist_r1, other.qscore_dist_r1);
	merge_histogram(qscore_dist_r2, other.qscore_dist_r2);
}

StatisticsReads StatisticsReads::fromBam(const QString& filename, const QString& reference, bool single_end, int threads)
{
	if (threads<1) THROW(ArgumentException, "Read QC thread count must be positive!");
	StatisticsReads result(single_end);
	BamReader reader(filename, reference, std::min(threads, 4));
	reader.skipTags();
	BamAlignment al;
	if (threads==1)
	{
		while (reader.getNextAlignment(al)) result.update(al);
		return result;
	}

	struct Read
	{
		size_t offset;
		int length;
		bool is_read1;
	};
	struct Batch
	{
		explicit Batch(bool single_end) : stats(single_end), available(1) {}
		StatisticsReads stats;
		QSemaphore available;
		std::exception_ptr error;
		std::vector<Read> reads;
		std::vector<uint8_t> data;
	};
	//Two reusable batches per worker bound queued data independently of input file size.
	//An individual long read can exceed the byte limit and is processed in its own batch.
	const size_t max_reads = 16384;
	const size_t max_bytes = 4*1024*1024;
	std::vector<std::unique_ptr<Batch>> batches;
	for (int i=0; i<threads; ++i)
	{
		for (int j=0; j<2; ++j)
		{
			batches.emplace_back(new Batch(single_end));
			batches.back()->reads.reserve(max_reads);
			batches.back()->data.reserve(max_bytes);
		}
	}
	//Declared after batches so all tasks finish before their data is destroyed, even on exceptions.
	QThreadPool pool;
	pool.setMaxThreadCount(threads);
	size_t next_batch = 0;
	auto acquire_batch = [&]()
	{
		Batch* batch = batches[next_batch].get();
		next_batch = (next_batch+1)%batches.size();
		batch->available.acquire();
		if (batch->error) std::rethrow_exception(batch->error);
		batch->reads.clear();
		batch->data.clear();
		return batch;
	};
	auto submit_batch = [&](Batch* batch)
	{
		pool.start([batch]()
		{
			try
			{
				for (const Read& read : batch->reads)
				{
					const uint8_t* bases = batch->data.data() + read.offset;
					batch->stats.updateBamData(read.length, bases, bases+(static_cast<size_t>(read.length)+1)/2, read.is_read1);
				}
			}
			catch (...)
			{
				batch->error = std::current_exception();
			}
			batch->available.release();
		});
	};
	Batch* batch = acquire_batch();
	while (reader.getNextAlignment(al))
	{
		if (al.isSecondaryAlignment() || al.isSupplementaryAlignment()) continue;
		const int length = al.length();
		const size_t packed_length = (static_cast<size_t>(length)+1)/2;
		const size_t bytes = packed_length + length;
		if (!batch->reads.empty() && (batch->reads.size()>=max_reads || batch->data.size()+bytes>max_bytes))
		{
			submit_batch(batch);
			batch = acquire_batch();
		}
		const size_t offset = batch->data.size();
		batch->data.resize(offset+bytes);
		if (length>0)
		{
			std::memcpy(batch->data.data()+offset, al.baseData(), packed_length);
			std::memcpy(batch->data.data()+offset+packed_length, al.qualityData(), length);
		}
		batch->reads.push_back({offset, length, al.isRead1()});
	}
	if (!batch->reads.empty()) submit_batch(batch);
	pool.waitForDone();
	for (const auto& finished : batches)
	{
		if (finished->error) std::rethrow_exception(finished->error);
		result.merge(finished->stats);
	}
	return result;
}

QCCollection StatisticsReads::getResult()
{
	//create output values
	QCCollection output;

	long long total_reads = c_forward_ + c_reverse_;
	long long c_base_n = 0;
	long long c_base_gc = 0;
	long long bases_total = 0;
	foreach(const Pileup& pileup, pileups_)
	{
		c_base_n += pileup.n();
		c_base_gc += pileup.g() + pileup.c();
		bases_total += pileup.depth(false, true);
	}

	output.insert(QCValue("read count", total_reads, "Total number of reads (forward and reverse reads of paired-end sequencing count as two reads).", "QC:2000005"));
	QString lengths = "";
	QList<int> tmp = read_lengths_.keys();
	int longest_read = tmp.last();
	bool is_longread = single_end_ && longest_read>=10000;
	if (tmp.size()<4)
	{
		lengths = QString::number(tmp[0]);
		for (int i=1; i<tmp.size(); ++i)
		{
			lengths += ", " + QString::number(tmp[i]);
		}
	}
    else
	{
		lengths = QString::number(tmp[0]) + "-" + QString::number(longest_read);
	}
	output.insert(QCValue("read length", lengths, "Raw read length of a single read before trimming. Comma-separated list of lenghs or length range, if reads have different lengths.", "QC:2000006"));
	output.insert(QCValue("bases sequenced (MB)", (double)bases_sequenced_/1000000.0, "Bases sequenced in total (in megabases).", "QC:2000049"));
    output.insert(QCValue("Q20 read percentage", 100.0*c_read_q20_/total_reads, "The percentage of reads with a mean base quality score greater than Q20.", "QC:2000007"));
	output.insert(QCValue("Q20 base percentage", 100.0*c_base_q20_/bases_total, "The percentage of bases with a minimum quality score of Q20.", "QC:2000148"));
	output.insert(QCValue("Q30 base percentage", 100.0*c_base_q30_/bases_total, "The percentage of bases with a minimum quality score of Q30.", "QC:2000008"));
	output.insert(QCValue("no base call percentage", 100.0*c_base_n/bases_total, "The percentage of bases without base call (N).", "QC:2000009"));
	output.insert(QCValue("gc content percentage", 100.0*c_base_gc/(bases_total-c_base_n), "The percentage of bases that are called to be G or C.", "QC:2000010"));

	//determine N50
	if (single_end_)
	{
		//calculate N50 value
		long long bases = 0;
		int n50 = 0;
		QMapIterator<int,long long> it(read_lengths_);
		it.toBack();
		while(it.hasPrevious())
		{
			it.previous();
			bases += it.key() * it.value();

			// break if 50% of bases_sequenced is reached
			if(bases > (bases_sequenced_/2))
			{
				n50 = it.key();
				break;
			}
		}
		output.insert(QCValue("N50 read length (bp)", n50, "Minimum read length to reach 50% of sequenced bases.", "QC:2000131"));
	}

	//determine N95 to exclude reads with excessive length from plots for long-read
	int n95 = -1;
	if (is_longread)
	{
		long long bases = 0;
		QMapIterator<int,long long> it(read_lengths_);
		while (it.hasNext())
		{
			it.next();
			bases += it.key() * it.value();

			//break if 95% of bases_sequenced is reached
			if(bases > 0.95*bases_sequenced_)
			{
				n95 = it.key();
				break;
			}
		}

		//round depending on size to get nicer plots
		if (longest_read<=100000)
		{
			n95 = std::ceil(n95/1000.0) * 1000;
		}
		else
		{
			n95 = std::ceil(n95/10000.0) * 10000;
		}
	}

	//create output base distribution plot
	int cycles = longest_read;
	if (is_longread) cycles = std::min(n95, cycles);
	QVector<double> line_a(cycles), line_c(cycles), line_g(cycles), line_t(cycles), line_n(cycles), line_gc(cycles), line_x(cycles);
	int i=0;
	foreach(const Pileup& pileup, pileups_)
	{
		double depth_no_n = pileup.depth(false);
		line_a[i] = 100.0 * pileup.a() / depth_no_n;
		line_c[i] = 100.0 * pileup.c() / depth_no_n;
		line_g[i] = 100.0 * pileup.g() / depth_no_n;
		line_t[i] = 100.0 * pileup.t() / depth_no_n;
		line_n[i] = 100.0 * pileup.n() / (depth_no_n + pileup.n());
		line_gc[i] = line_g[i] + line_c[i];
		line_x[i] = i+1;
		++i;
		if(is_longread && i >= cycles) break;
	}
	LinePlot plot;
	plot.setXLabel("cycle");
	plot.setYLabel("base [%]");
	plot.setYRange(0.0, 100.0);
	plot.setXValues(line_x);
	plot.addLine(line_a, "A");
	plot.addLine(line_c, "C");
	plot.addLine(line_g, "G");
	plot.addLine(line_t, "T");
	plot.addLine(line_n, "N");
	plot.addLine(line_gc, "GC");
	QString plotname = Helper::tempFileName(".png");
	plot.store(plotname);
	output.insert(QCValue::ImageFromFile("base distribution plot", plotname, "Base distribution plot per cycle.", "QC:2000011"));
	QFile::remove(plotname);

	//create output quality distribution plot
	for(int j=0; j<qualities1_.count(); ++j)
	{
		int depth = pileups_[j].depth(false, true);
		//divide by 2 if paired-end reads
		if(c_reverse_ > 0) depth /= 2;
		qualities1_[j] /= depth;
		qualities2_[j] /= depth;
	}
	if (is_longread)
	{
		//short quality lines
		qualities1_ = qualities1_.mid(0, cycles);
		qualities2_ = qualities2_.mid(0, cycles);
	}

	LinePlot plot2;
	plot2.setXLabel("cycle");
	plot2.setYLabel("mean Q score");
	plot2.setYRange(0.0, 41.5);
	plot2.setXValues(line_x);
	plot2.addLine(qualities1_, "forward reads");
	if (c_reverse_>0)
	{
		plot2.addLine(qualities2_, "reverse reads");
	}
	QString plotname2 = Helper::tempFileName(".png");
	plot2.store(plotname2);
	output.insert(QCValue::ImageFromFile("Q score plot", plotname2, "Mean Q score per cycle for forward/reverse reads.", "QC:2000012"));
	QFile::remove(plotname2);

	// plot Q score distribution
	LinePlot plot2b;
	plot2b.setXLabel("read Q score");
	plot2b.setYLabel("reads [%]");
	plot2b.setYRange(0, 100);
	plot2b.setXValues(qscore_dist_r1.xCoords());
	plot2b.addLine(qscore_dist_r1.yCoords(true), "forward reads");
	if (c_reverse_>0)
	{
		plot2b.addLine(qscore_dist_r2.yCoords(true), "reverse reads");
	}
	QString plotname2b = Helper::tempFileName(".png");
	plot2b.store(plotname2b);
	output.insert(QCValue::ImageFromFile("read Q score distribution", plotname2b, "Distrubition of the mean forward/reverse Q score for each read.", "QC:2000138"));
	QFile::remove(plotname2b);

	//calculate QC metrics specific for single-end and or long-read
	if(single_end_)
	{
		//create read length histogram
		QMapIterator<int,long long> it(read_lengths_);
		int hist_min = std::max(0, read_lengths_.firstKey() - 20);
		int hist_max = (is_longread ? n95 : longest_read) + 20;

		Histogram read_length_hist = Histogram(hist_min, hist_max, (hist_max-hist_min)/60);
		it.toFront();
		while(it.hasNext())
		{
			it.next();
			for (int i = 0; i < it.value(); ++i) read_length_hist.inc(it.key(), true);
		}

		//add read length histogram
		BarPlot plot3;
		plot3.setXLabel("read length (bp)");
		plot3.setYLabel("reads [%]");
		plot3.setYRange(0, read_length_hist.maxValue(true) + 1);
		plot3.setXRange(-2, read_length_hist.binCount() + 2);
		QList<QString> bins;
		foreach (double x, read_length_hist.xCoords())
		{
			if(((int) x) % 10 == 0)
			{
				bins << QString::number((int) x);
			}
			else
			{
				bins << "";
			}
		}
		plot3.setValues(read_length_hist.yCoords(true).toList(), bins);
		QString plotname3 = Helper::tempFileName(".png");
		plot3.store(plotname3);
		output.insert(QCValue::ImageFromFile("Read length histogram", plotname3, "Histogram of read lengths", "QC:2000132"));
		QFile::remove(plotname3);

		//median/mode base q score and base q score histogram
		QList<QString> labels;
		QList<double> values;
		long long max_count = 0;
		int mode_base_q_score = 0;
		int median_base_q_score = -1;
		long long bases_checked = 0.0;
		for (int i = 0; i <= 60; ++i) //limit plot to 60
		{
			labels << QString::number(i);
			long long base_count = base_qualities_[i];
			values << (100.0 * base_count) / bases_sequenced_;

			//determine mode
			if (base_count>=max_count)
			{
				max_count = base_count;
				if (i < 50) mode_base_q_score = i; //ignore peak at 50
			}

			//get median q score
			bases_checked += base_count;
			if (median_base_q_score==-1 && bases_checked*2 >= bases_sequenced_)
			{
				median_base_q_score = i;
			}
		}
		BarPlot plot4;
		plot4.setXLabel("Q score");
		plot4.setYLabel("bases [%]");
		plot4.setYRange(0, 100);
		plot4.setXRange(0, 60);
		plot4.setValues(values, labels);
		QString plotname4 = Helper::tempFileName(".png");
		plot4.store(plotname4);
		output.insert(QCValue::ImageFromFile("base Q score histogram", plotname4, "Histogram of base Q scores.", "QC:2000143"));
		QFile::remove(plotname4);
		output.insert(QCValue("median base Q score", median_base_q_score, "Median Q score of all bases of the sample.", "QC:2000144"));
		output.insert(QCValue("mode base Q score", mode_base_q_score, "Most frequent Q score of all bases of the sample.", "QC:2000145"));

		//median/mode read q score
		max_count = 0;
		int mode_read_q_score = 0;
		int median_read_q_score = -1;
		long long reads_checked = 0;
		for (int i = 0; i < read_qualities_.size(); ++i)
		{
			long long read_count = read_qualities_[i];
			if (read_count >= max_count)
			{
				max_count = read_count;
				mode_read_q_score = i;
			}

			// get median q score
			reads_checked += read_count;
			if (median_read_q_score==-1 && reads_checked*2 >= c_forward_)
			{
				median_read_q_score = i;
			}
		}

		output.insert(QCValue("median read Q score", median_read_q_score, "Median Q score of all reads of the sample.", "QC:2000146"));
		output.insert(QCValue("mode read Q score", mode_read_q_score, "Most frequent Q score of all reads of the sample.", "QC:2000147"));
	}

	return output;
}
