#ifndef CHUNKPROCESSOR_H
#define CHUNKPROCESSOR_H

#include <QRunnable>
#include <QByteArray>
#include "Auxilary.h"
#include "BigWigReader.h"

class ChunkProcessor
		:public QRunnable
{
public:
	ChunkProcessor(AnalysisQueue& queue, const QByteArray& name, const QByteArray& bw_filepath, const QString& modus);
	void run() override;
private:
	void process(AnalysisJob& job, BigWigReader& reader);
	QList<float> getAnnotation(BigWigReader& reader, const QByteArray& chr, int start, int end, const QByteArray& ref, const QByteArray& alt);
	QList<float> interpretIntervals(const QList<BigWigReader::OverlappingInterval>& intervals, int start, int end);
	AnalysisQueue& queue_;
	const QByteArray name_;
	const QByteArray bw_filepath_;
	const QString modus_;
};

#endif // CHUNKPROCESSOR_H
