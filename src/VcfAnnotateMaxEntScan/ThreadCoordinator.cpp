#include "ThreadCoordinator.h"
#include "Exceptions.h"
#include "InputWorker.h"
#include "ChunkProcessor.h"
#include "OutputWorker.h"
#include "Helper.h"
#include "VersatileFile.h"

ThreadCoordinator::ThreadCoordinator(QObject* parent, const Parameters& params, const QSharedPointer<const MetaData>& meta)
	: QObject(parent)
	, params_(params)
	, meta_(meta)
{
	//set number of threads
	thread_pool_read_.setMaxThreadCount(1);
	thread_pool_annotate_.setMaxThreadCount(params_.threads);
	thread_pool_write_.setMaxThreadCount(1);

	//create analysis job pool
	for (int i=0; i<params_.prefetch; ++i)
	{
		AnalysisJob job;
		job.index = i;
		job_pool_ << job;
	}

	//open output stream
	out_stream_ = Helper::openFileForWriting(params_.out, true);

	//open input steam
	in_stream_ = QSharedPointer<VersatileFile>(new VersatileFile(params_.in, true));
	in_stream_->open(QFile::ReadOnly|QFile::Text, false);

	//initially fill thread pool with analysis jobs
	for (int i=0; i<params_.prefetch; ++i)
	{
		read(i);
	}
}

ThreadCoordinator::~ThreadCoordinator()
{
    if (params_.debug) QTextStream(stdout) << "Destroying ThreadCoordinator" << Qt::endl;
}

void ThreadCoordinator::read(int i)
{
    if (params_.debug) QTextStream(stdout) << "ThreadCoordinator::read(" << i << ")" << Qt::endl;

	InputWorker* worker = new InputWorker(job_pool_[i], in_stream_, params_);
	connect(worker, SIGNAL(error(int,QString)), this, SLOT(error(int,QString)));
	connect(worker, SIGNAL(done(int)), this, SLOT(annotate(int)));
	connect(worker, SIGNAL(inputDone(int)), this, SLOT(inputDone(int)));
	thread_pool_read_.start(worker);
}

void ThreadCoordinator::annotate(int i)
{
    if (params_.debug) QTextStream(stdout) << "ThreadCoordinator::annotate(" << i << ")" << Qt::endl;

	// The single reader delivers chunks in input order.
	job_pool_[i].chunk_nr = next_chunk_++;
	ChunkProcessor* worker = new ChunkProcessor(job_pool_[i], *meta_, params_);
	connect(worker, SIGNAL(done(int)), this, SLOT(write(int)));
	connect(worker, SIGNAL(error(int,QString)), this, SLOT(error(int,QString)));
	thread_pool_annotate_.start(worker);
}

void ThreadCoordinator::write(int i)
{
    if (params_.debug) QTextStream(stdout) << "ThreadCoordinator::write(" << i << ")" << Qt::endl;

	// Queue only consecutive chunks on the single writer. A later chunk can
	// finish first without repeatedly submitting a worker to retry it.
	ready_to_write_.insert(job_pool_[i].chunk_nr, i);
	while (ready_to_write_.contains(next_write_))
	{
		int index = ready_to_write_.take(next_write_++);
		OutputWorker* worker = new OutputWorker(job_pool_[index], out_stream_, params_);
		connect(worker, SIGNAL(error(int,QString)), this, SLOT(error(int,QString)));
		connect(worker, SIGNAL(done(int)), this, SLOT(read(int)));
		thread_pool_write_.start(worker);
	}
}

void ThreadCoordinator::error(int /*i*/, QString message)
{
	THROW(Exception, message);
}

void ThreadCoordinator::inputDone(int /*i*/)
{
	// A job returns to the reader only after its output has been written.
	++finished_jobs_;
	if (finished_jobs_==1) QTextStream(stdout) << "Reading input done" << Qt::endl;
	if (finished_jobs_==job_pool_.size())
	{
		QTextStream(stdout) << "Annotation jobs finished" << Qt::endl;
		emit finished();
	}
}
