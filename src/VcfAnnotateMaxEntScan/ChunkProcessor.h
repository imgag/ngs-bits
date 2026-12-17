#ifndef CHUNKPROCESSOR_H
#define CHUNKPROCESSOR_H

#include <QObject>
#include <QRunnable>
#include "Auxilary.h"

class ChunkProcessor
	: public QObject
	, public QRunnable
{
	Q_OBJECT

public:
	ChunkProcessor(AnalysisJob &job, const MetaData& meta, const Parameters& params);
	~ChunkProcessor();
	virtual void run() override;

signals:
	void done(int i); //signal emitted when job was successful
	void error(int i, QString message); //signal emitted when job failed

private:
	bool get_seqs(const Variant& variant, int slice_start, int length, bool is_minus_strand, Sequence& ref_seq, Sequence& alt_seq);
	QByteArray runMES(const Variant& variant, const QVector<int>& transcripts);
	QByteArray runSWA(const Variant& variant, const QVector<int>& transcripts);
	QByteArray slidingScores(const Variant& variant, bool minus_strand, MaxEntScan::Site site);
	QByteArray format_score(float score) const;

	AnalysisJob& job_;
	const MetaData& meta_;
	const Parameters& params_;

	// Most recent FASTA interval, before allele replacement or strand conversion.
	Chromosome ref_chr_;
	int ref_start_ = 0;
	Sequence ref_context_;
};

#endif // CHUNKPROCESSOR_H
