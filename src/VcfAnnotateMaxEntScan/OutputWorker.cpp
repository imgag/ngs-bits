#include "OutputWorker.h"

OutputWorker::OutputWorker(AnalysisJob& job, QSharedPointer<QFile> out_stream, Parameters& params)
	: QRunnable()
	, job_(job)
	, out_stream_(out_stream)
	, params_(params)
{
    if (params_.debug) QTextStream(stdout) << "OutputWorker(): " << job_.index << Qt::endl;
}

OutputWorker::~OutputWorker()
{
    if (params_.debug) QTextStream(stdout) << "~OutputWorker(): " << job_.index << Qt::endl;
}


void OutputWorker::run()
{
	try
	{
		if (out_stream_->write(job_.output)!=job_.output.size())
		{
			THROW(FileAccessException, "Could not write output: " + out_stream_->errorString());
		}
		job_.output.clear();
		emit done(job_.index);
	}
	catch(Exception& e)
	{
		emit error(job_.index, e.message());
	}
}
