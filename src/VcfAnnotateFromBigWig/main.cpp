#include "ToolBase.h"
#include "Helper.h"
#include "Exceptions.h"
#include <QFile>
#include <QList>
#include "Auxilary.h"
#include "ChunkProcessor.h"
#include "OutputWorker.h"
#include <QThreadPool>

class ConcreteTool
		: public ToolBase
{
	Q_OBJECT

public:
	ConcreteTool(int& argc, char *argv[])
		: ToolBase(argc, argv)
	{
	}

	virtual void setup()
	{
		setDescription("Annotates the INFO column of a VCF with data from a bigWig file.");
		setExtendedDescription(extendedDescription());

		addInfile("in", "Input VCF file. If unset, reads from STDIN.", false, true);
		addOutfile("out", "Output VCF or VCF or VCF.GZ file. If unset, writes to STDOUT.", true, true);
		addInfile("bw", "BigWig file containing the data to be used in the annotation.", false, true);
		addString("name", "Name of the new INFO column.", false);
		QStringList modi;
		modi << "max" << "min" << "avg" << "none";
		addEnum("mode", "Annotate mode: How the annotation is chosen when multiple bases are affected.", false, modi);
		//optional
		addInt("threads", "The number of threads used to read, process and write files.", true, 1);
		addInt("block_size", "Number of lines processed in one chunk.", true, 5000);
		addInt("prefetch", "Maximum number of blocks that may be pre-fetched into memory.", true, 64);
		addInt("debug", "Enables debug output at the given interval in milliseconds (disabled by default, cannot be combined with writing to STDOUT).", true, -1);

		changeLog(2026, 12, 14, "Speed improvements.");
		changeLog(2022, 01, 14, "Initial implementation.");
	}

	QStringList extendedDescription()
	{
		QStringList desc;

		desc << "The annotation is decided according the following rules:";
		desc << "Insertions are not annotated.";
		desc << "SNPs are annotated according to the corresponding value in the bigWig file. If the file has no corresponding value no annotation is written.";
		desc << "MNPs, complex INDELs and Deletions the annotated value is choosen according to the given mode:";
		desc << "max - maximum; min - minimum; avg - average; of the values in the affected reference region.";
		desc << "none - regions that affect multiple reference bases are not annotated.";

		return desc;
	}

	virtual void main()
	{
		//open input/output streams
		QString in = getInfile("in");
		QString out = getOutfile("out");

		QString bw_path = getInfile("bw");
		QString name = getString("name");
		QString mode = getEnum("mode");

		//init multithreading
		int block_size = getInt("block_size");
		int threads = getInt("threads");
		int prefetch = getInt("prefetch");
		int debug = getInt("debug");

		// check parameter:
		if (block_size < 1) THROW(ArgumentException, "Parameter 'block_size' has to be greater than zero!");
		if (threads < 1) THROW(ArgumentException, "Parameter 'threads' has to be greater than zero!");
		if (prefetch < threads) THROW(ArgumentException, "Parameter 'prefetch' has to be at least number of used threads!");
		if (out.isEmpty() && (debug > 0)) THROW(ArgumentException, "Parameter 'progress' cannot be combined with writing to STDOUT!");

		//open input/output streams
		if(!in.isEmpty() && in==out)
		{
			THROW(ArgumentException, "Input and output files must be different when streaming!");
		}
		QSharedPointer<QFile> in_p = Helper::openFileForReading(in, true);

		AnalysisQueue queue;
		QThreadPool analysis_pool;
		analysis_pool.setMaxThreadCount(threads + 1);

		QElapsedTimer timer;
		QTextStream outstream(stdout);
		if (debug > 0) timer.start();
		const unsigned long wait_timeout = debug > 0 ? static_cast<unsigned long>(debug) : ULONG_MAX;
		// debug output, called with the queue mutex held
		auto report_progress = [&]()
		{
			if (debug > 0 && timer.elapsed() >= debug)
			{
				outstream << Helper::dateTime() << " debug - queued: " << queue.pending.size() << " completed: " << queue.completed.size() << " chunks in progress: " << queue.chunks_in_progress << Qt::endl;
				timer.restart();
			}
		};

		try
		{
			analysis_pool.start(new OutputWorker(queue, out));
			for (int i = 0; i < threads; ++i)
			{
				analysis_pool.start(new ChunkProcessor(queue, name.toUtf8(), bw_path.toUtf8(), mode));
			}

			int current_chunk = 0;
			// feeding the input in chunks
			while (!in_p->atEnd())
			{
				{
					QMutexLocker locker(&queue.mutex);
					while (queue.chunks_in_progress >= prefetch && queue.error.isEmpty())
					{
						queue.changed.wait(&queue.mutex, wait_timeout);
						report_progress();
					}
					if (!queue.error.isEmpty()) break;
					++queue.chunks_in_progress;
				}

				AnalysisJob job;
				job.chunk_id = current_chunk++;
				for (int i = 0; i < block_size && !in_p->atEnd(); ++i)
				{
					job.current_chunk.append(in_p->readLine());
				}
				if (in_p->error() != QFileDevice::NoError) THROW(FileAccessException, "Could not read input: " + in_p->errorString());

				QMutexLocker locker(&queue.mutex);
				if (!queue.error.isEmpty()) break;
				queue.pending.enqueue(std::move(job));
				queue.changed.wakeAll();
				report_progress();
			}
			in_p->close();

			// wait for all workers to finish (or to fail)
			{
				QMutexLocker locker(&queue.mutex);
				queue.input_done = true;
				queue.changed.wakeAll();
				while (queue.chunks_in_progress > 0 && queue.error.isEmpty())
				{
					queue.changed.wait(&queue.mutex, wait_timeout);
					report_progress();
				}
			}
		}
		catch (const Exception& e)
		{
			queue.fail(e.message());
		}
		catch (...)
		{
			queue.fail("VCF annotation stopped");
		}

		// A worker can report an initialization error even if the input was empty.
		analysis_pool.waitForDone();
		if (!queue.error.isEmpty())
		{
			// Exceptions cannot safely unwind through Qt's event loop on macOS ARM.
			QTextStream err(stderr);
			err << applicationName() << " " << version() << Qt::endl;
			err << "Exception: " << queue.error << Qt::endl;
			setExitErrorState(true);
			return;
		}
		if (debug > 0) outstream << Helper::dateTime() << " analysis finished" << Qt::endl;
	}
};

#include "main.moc"

int main(int argc, char *argv[])
{
	ConcreteTool tool(argc, argv);
	return tool.execute();
}

