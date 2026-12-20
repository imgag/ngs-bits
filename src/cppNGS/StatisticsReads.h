#ifndef STATISTICSREADS_H
#define STATISTICSREADS_H

#include "cppNGS_global.h"
#include "FastqFileStream.h"
#include "QCCollection.h"
#include "Pileup.h"
#include <QMap>
#include "BamReader.h"
#include "Histogram.h"

///Read statistics for quality control.
class CPPNGSSHARED_EXPORT StatisticsReads
{
public:

	///Read direction.
	enum ReadDirection
	{
		FORWARD, ///<Read 1
		REVERSE  ///<Read 2
	};

	///Constructor.
	StatisticsReads(bool single_end=false);
	///Updates the statistics based on the given read
	void update(const FastqEntry& entry, ReadDirection direction);
	///Updates the statistics based on the given alignment
	void update(const BamAlignment& al);
	///Calculates read statistics from BAM/CRAM using bounded batches. Threads must be positive.
	///Uses 'threads' QC workers and up to four additional decompression workers; one uses the serial path.
	static StatisticsReads fromBam(const QString& filename, const QString& reference, bool single_end=false, int threads=1);

	///Returns the statistics result.
	QCCollection getResult();

private:
	void updateBamData(int cycles, const uint8_t* bases, const uint8_t* qualities, bool is_read1);
	//Merge accumulators before getResult(), which normalizes the per-cycle qualities.
	void merge(const StatisticsReads& other);

	bool single_end_;
	long long c_forward_;
	long long c_reverse_;
	QMap<int,long long> read_lengths_;
    long long bases_sequenced_;
	long long c_read_q20_;
	long long c_base_q20_;
	long long c_base_q30_;
	QVector<Pileup> pileups_;
	QVector<double> qualities1_;
	QVector<double> qualities2_;
	Histogram qscore_dist_r1;
	Histogram qscore_dist_r2;
	QVector<long long> base_qualities_;
	QVector<long long> read_qualities_;
};

#endif // STATISTICSREADS_H
