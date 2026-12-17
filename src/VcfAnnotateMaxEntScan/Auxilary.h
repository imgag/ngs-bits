#ifndef AUXILARY_H
#define AUXILARY_H

#include <QByteArrayList>
#include <QString>

#include "Transcript.h"
#include "ChromosomalIndex.h"
#include "MaxEntScan.h"

//Tool parameters
struct Parameters
{
	QString in;
	QString out;
	QString tag;
	QString tag_swa;
	int decimals;
	float min_score;
	int prefetch;
	int threads;
	int block_size;
	bool debug;
	bool swa;
};

//Analysis data for worker thread
struct AnalysisJob
{
	int index; //job index [0-prefetch] used to identify jobs in slots
	int chunk_nr = -1; //chunk number used to write chunks in input order
	QByteArrayList lines;
	QByteArray output;
};

// The index refers to the sorted list, so keep both alive for all workers.
struct MetaData
{
	Q_DISABLE_COPY(MetaData)

	const QString reference;
	const TranscriptList transcripts;
	const ChromosomalIndex<TranscriptList> transcript_index;
	const MaxEntScan scores;
	const QByteArrayList annotation_header_lines;

	MetaData(const QString& reference, const TranscriptList& transcripts, const MaxEntScan& scores, const QByteArrayList& annotation_header_lines)
		: reference(reference)
		, transcripts(transcripts)
		, transcript_index(this->transcripts)
		, scores(scores)
		, annotation_header_lines(annotation_header_lines)
	{
	}
};

#endif // AUXILARY_H
