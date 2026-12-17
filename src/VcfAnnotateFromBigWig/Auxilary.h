#ifndef AUXILARY_H
#define AUXILARY_H

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QMutex>
#include <QMutexLocker>
#include <QQueue>
#include <QString>
#include <QWaitCondition>

struct AnalysisJob
{
	QList<QByteArray> current_chunk;
	QList<QByteArray> current_chunk_processed;
	int chunk_id = 0;
};

// Each chunk is owned by one thread at a time.
struct AnalysisQueue
{
	QMutex mutex;                     // Protects shared queue state.
	QWaitCondition changed;           // Signals queue state changes to waiting threads.
	QQueue<AnalysisJob> pending;      // Chunks waiting for a worker.
	QMap<int, AnalysisJob> completed; // Processed chunks keyed by ID for writing in input order.
	int chunks_in_progress = 0;       // Counts queued, processing, and unwritten chunks.
	bool input_done = false;          // True when no more chunks will be queued.
	QString error;                    // Empty until the first error.

	// Record the first error and wake all waiting threads so they can stop.
	void fail(const QString& message)
	{
		QMutexLocker locker(&mutex);
		if (error.isEmpty()) error = message.isEmpty() ? "VCF annotation failed" : message;
		changed.wakeAll();
	}
};

#endif // AUXILARY_H
