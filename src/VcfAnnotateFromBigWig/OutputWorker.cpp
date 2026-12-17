#include "OutputWorker.h"

#include "Exceptions.h"
#include "Helper.h"

OutputWorker::OutputWorker(AnalysisQueue& queue, const QString& output_filename)
	: queue_(queue)
	, output_filename_(output_filename)
{
}

void OutputWorker::run()
{
	try
	{
		QSharedPointer<QFile> output = Helper::openFileForWriting(output_filename_, true);
		int next_chunk = 0;
		while (true)
		{
			AnalysisJob job;
			{
				QMutexLocker locker(&queue_.mutex);
				while (!queue_.completed.contains(next_chunk) && queue_.error.isEmpty() && !(queue_.input_done && queue_.chunks_in_progress == 0))
				{
					queue_.changed.wait(&queue_.mutex);
				}
				if (!queue_.error.isEmpty() || (queue_.input_done && queue_.chunks_in_progress == 0)) return;
				auto it = queue_.completed.find(next_chunk);
				job = std::move(it.value());
				queue_.completed.erase(it);
			}

			for (const QByteArray& line : job.current_chunk_processed)
			{
				qint64 written = 0;
				while (written < line.size())
				{
					qint64 count = output->write(line.constData() + written, line.size() - written);
					if (count <= 0) THROW(FileAccessException, "Could not write output: " + output->errorString());
					written += count;
				}
			}
			if (!output->flush()) THROW(FileAccessException, "Could not flush output: " + output->errorString());
			job.current_chunk_processed.clear();
			++next_chunk;

			QMutexLocker locker(&queue_.mutex);
			--queue_.chunks_in_progress;
			queue_.changed.wakeAll();
		}
	}
	catch (const Exception& e)
	{
		queue_.fail(e.message());
	}
	catch (...)
	{
		queue_.fail("Unexpected error in the VCF output worker");
	}
}
