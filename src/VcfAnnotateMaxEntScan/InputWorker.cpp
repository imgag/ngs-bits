#include "InputWorker.h"
#include "Exceptions.h"

InputWorker::InputWorker(AnalysisJob& job, QSharedPointer<VersatileFile> in_stream, Parameters& params)
	: QObject()
	, QRunnable()
	, job_(job)
	, in_stream_(in_stream)
	, params_(params)
{
    if (params_.debug) QTextStream(stdout) << "InputWorker(): " << job_.index << Qt::endl;
}

InputWorker::~InputWorker()
{
    if (params_.debug) QTextStream(stdout) << "~InputWorker(): " << job_.index << Qt::endl;
}

void InputWorker::run()
{
	try
	{
		// Each job signals inputDone once, when it has no more data to process.
		if (in_stream_->atEnd())
		{
			emit inputDone(job_.index);
			return;
		}

		job_.lines.reserve(params_.block_size);
		while (job_.lines.size()<params_.block_size && !in_stream_->atEnd())
		{
			QByteArray line = in_stream_->readLine();
			// QFile::readLine may leave a large buffer attached to each short line.
			line.squeeze();
			job_.lines.append(std::move(line));
		}

		emit done(job_.index);
	}
	catch(Exception& e)
	{
		emit error(job_.index, e.message());
	}
}
