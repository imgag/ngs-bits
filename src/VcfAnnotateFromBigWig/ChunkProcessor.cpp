#include "ChunkProcessor.h"
#include "Exceptions.h"
#include "VcfFile.h"
#include <QFileInfo>
#include "VariantList.h"
#include "BigWigReader.h"

ChunkProcessor::ChunkProcessor(AnalysisQueue& queue, const QByteArray& name, const QByteArray& bw_filepath, const QString& modus)
	:QRunnable()
	, queue_(queue)
	, name_(name)
	, bw_filepath_(bw_filepath)
	, modus_(modus)
{
}

void ChunkProcessor::run()
{
	try
	{
		// Construct and use the reader in this worker thread, retaining its cache across chunks.
		BigWigReader reader(bw_filepath_);
		while (true)
		{
			AnalysisJob job;
			{
				QMutexLocker locker(&queue_.mutex);
				while (queue_.pending.isEmpty() && !queue_.input_done && queue_.error.isEmpty())
				{
					queue_.changed.wait(&queue_.mutex);
				}
				if (!queue_.error.isEmpty() || queue_.pending.isEmpty()) return;
				job = std::move(queue_.pending.head());
				queue_.pending.dequeue();
			}

			process(job, reader);

			QMutexLocker locker(&queue_.mutex);
			if (!queue_.error.isEmpty()) return;
			queue_.completed.insert(job.chunk_id, std::move(job));
			queue_.changed.wakeAll();
		}
	}
	catch (const Exception& e)
	{
		queue_.fail(e.message());
	}
	catch (...)
	{
		queue_.fail("Unexpected error in the BigWig processing worker");
	}
}

void ChunkProcessor::process(AnalysisJob& job, BigWigReader& reader)
{
	// read vcf file
	foreach(QByteArray line, job.current_chunk)
	{
		while (line.endsWith('\n') || line.endsWith('\r')) line.chop(1);

		//skip empty lines
		if (line.trimmed().isEmpty()) continue;

		//write out headers unchanged
		if (line.startsWith('#'))
		{
			//append header line for new annotation
			if (line.startsWith("#CHROM"))
			{
				job.current_chunk_processed.append("##INFO=<ID=" + name_ + ",Number=1,Type=Float,Description=\"Annotation from " + QFileInfo(bw_filepath_).fileName().toLatin1() + " (mode " + modus_.toLatin1() + ")\">\n");
			}
			job.current_chunk_processed.append(line + "\n");
			continue;
		}

		//split line and extract variant infos
		QList<QByteArray> parts = line.split('\t');
		if (parts.count()<VcfFile::MIN_COLS)
		{
			THROW(FileParseException, "VCF line with too few columns: " + line);
		}
		Chromosome chr = parts[0];
		bool ok = false;
		int start = parts[1].toInt(&ok);
		if (!ok)
		{
			THROW(FileParseException, "Could not convert VCF variant position '" + parts[1] + "' to integer!");
		}
		int end = start + parts[3].length(); //length of ref
		QByteArray ref = parts[3];
		QByteArray alt = parts[4];
		if (alt.contains(',')) // if alt contains a list of alternatives choose the first one.
		{
			alt = alt.split(',')[0];
		}
		//get annotation data
		QList<float> anno = getAnnotation(reader, chr.strNormalized(true), start, end, ref, alt);

        if (anno.length() == 0)
        {
            // if there is no annotation to add, append the line unchanged:
			job.current_chunk_processed.append(line + "\n");
            continue;
        }

		// add INFO column annotation
		if(parts[7] == ".") parts[7].clear(); // remove '.' if column was empty before
		if(!parts[7].isEmpty()) parts[7].append(';');
		parts[7].append(name_ + "=" + QByteArray::number(anno[0]));

		job.current_chunk_processed.append(parts.join('\t') + "\n");
	}

	// annotation of job finished, clear input to keep memory usage low
	job.current_chunk.clear();
}

QList<float> ChunkProcessor::getAnnotation(BigWigReader& reader, const QByteArray& chr, int start, int end, const QByteArray& ref, const QByteArray& alt)
{
	int offset = -1; // offset is -1 as the vcf file uses genome coordinates from 1 - N but bw-files from 0 - N-1

	if ( ! reader.containsChromosome(chr))
	{
		return QList<float>();
	}

	// insertions are not annotated:
    if (alt.length() > ref.length())
    {
        return QList<float>();
    }

	if (ref[0] == alt[0])
	{
		return interpretIntervals(reader.getOverlappingIntervals(chr, start+1, end, offset), start+offset, end+offset);
	}

	return interpretIntervals(reader.getOverlappingIntervals(chr, start, end, offset), start+offset, end+offset);
}

QList<float> ChunkProcessor::interpretIntervals(const QList<BigWigReader::OverlappingInterval>& intervals, int start, int end)
{
    if (intervals.length() == 0)
    {
        return QList<float>();
    }
    else if (intervals.length() == 1)
    {
        return QList<float>{intervals[0].value};
    }
    else
    {
		if (modus_ == "max")
		{
			float max = std::numeric_limits<float>::lowest();
			foreach (const BigWigReader::OverlappingInterval& i, intervals)
			{
				if (i.value > max)
				{
					max = i.value;
				}
			}
			return QList<float>{max};
		}
		else if (modus_ == "min")
		{
			float min = std::numeric_limits<float>::max();
			foreach (const BigWigReader::OverlappingInterval& i, intervals)
			{
				if (i.value < min)
				{
					min = i.value;
				}
			}
			return QList<float>{min};
		}
		else if (modus_ == "avg")
		{
			QList<float> values;
			foreach(BigWigReader::OverlappingInterval ci, intervals)
			{
				// if the overlapping interval has size 1, the value has to be relevant
				if (ci.end - ci.start == 1)
				{
					values.append(ci.value);
					continue;
				}

				// for longer intervals add the value as often as it is within the given region
				for(int i=ci.start; i < (int) ci.end; i++)
				{
					if(i >= start && i < end)
					{
						values.append(ci.value);
					}

					if (i >= end)
					{
						break;
					}
				}
			}

			return QList<float>{std::accumulate(values.begin(), values.end(), (float) 0.0) / values.size()};
		}
		else if (modus_ == "none")
		{
			return QList<float>();
		}
		else
		{
			THROW(ArgumentException, "Unknown Modus." + modus_)
		}
    }
}
