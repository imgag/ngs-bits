#ifndef THREADCOORDINATOR_H
#define THREADCOORDINATOR_H

#include <QObject>
#include <QThreadPool>
#include <QHash>
#include <QFile>
#include <QSharedPointer>
#include "Auxilary.h"
#include "VersatileFile.h"

//coordinator class for multi-threading
class ThreadCoordinator
	: public QObject
{
	Q_OBJECT
public:
	ThreadCoordinator(QObject* parent, const Parameters& params, const QSharedPointer<const MetaData>& meta);
	~ThreadCoordinator();

signals:
	void finished();

public slots:
	void read(int i);
	void annotate(int i);
	void write(int i);
	void error(int i, QString message);

	void inputDone(int i);

private:
	Parameters params_;
	QSharedPointer<const MetaData> meta_;
	QSharedPointer<VersatileFile> in_stream_;
	QSharedPointer<QFile> out_stream_;
	QList<AnalysisJob> job_pool_;
	QThreadPool thread_pool_read_;
	QThreadPool thread_pool_annotate_;
	QThreadPool thread_pool_write_;

	int next_chunk_ = 0;
	int next_write_ = 0;
	QHash<int, int> ready_to_write_; // chunk number to job index
	int finished_jobs_ = 0;
};

#endif // THREADCOORDINATOR_H

