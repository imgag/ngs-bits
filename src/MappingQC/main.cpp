#include "BedFile.h"
#include "ToolBase.h"
#include "Helper.h"
#include "Statistics.h"
#include "Exceptions.h"
#include "Settings.h"
#include "StatisticsReads.h"
#include <QFileInfo>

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
		setDescription("Calculates QC metrics based on mapped NGS reads.");
		addInfile("in", "Input BAM/CRAM file.", false, true);
		//optional
		addOutfile("out", "Output qcML file. If unset, writes to STDOUT.", true);
		addInfile("roi", "Input target region BED file (for panel, WES, etc.).", true, true);
		addFlag("wgs", "WGS mode without target region. Genome information is taken from the BAM/CRAM file.");
		addFlag("rna", "RNA mode without target region. Genome information is taken from the BAM/CRAM file.");
		addFlag("txt", "Writes TXT format instead of qcML.");
		addInt("min_mapq", "Minmum mapping quality to consider a read mapped.", true, 1);
		addFlag("no_cont", "Disables sample contamination calculation, e.g. for tumor or non-human samples.");
		addFlag("debug", "Enables verbose debug outout.");
		addEnum("build", "Genome build used to generate the input (needed for WGS and contamination only).", true, QStringList() << "hg38" << "non_human", "hg38");
		addInfile("ref", "Reference genome FASTA file. If unset 'reference_genome' from the 'settings.ini' file is used.", true, false);
		addFlag("cfdna", "Add additional QC parameters for cfDNA samples. Only supported mit '-roi'.");
		addInfile("somatic_custom_bed", "Somatic custom region of interest (subpanel of actual roi). If specified, additional depth metrics will be calculated.", true, true);
		addOutfile("read_qc", "If set, a read QC file in qcML format is created (just like ReadQC/SeqPurge).", true);
		addInt("threads", "Worker threads for raw read QC. Use 1 for serial processing.", true, 4);
		addFlag("single_end", "Enable single-end mode. Use for ONT, PacBio and Roche. Illumina single-end data is auto-detected based on paired reads.");

		//changelog
		changeLog(2026, 12, 20, "Parallelized raw read QC; added the threads parameter.");
		changeLog(2026,  7,  7, "Added support for short-read single-end (Roche). Renamed long_read parameter to single_end.");
		changeLog(2023, 11,  8, "Added long_read support.");
		changeLog(2023,  5, 12, "Added 'read_qc' parameter.");
		changeLog(2022,  5, 25, "Added new QC metrics to WGS mode.");
		changeLog(2021,  2,  9, "Added new QC metrics for uniformity of coverage (QC:2000057-QC:2000061).");
		changeLog(2020, 11, 27, "Added CRAM support.");
		changeLog(2018,  7, 11, "Added build switch for hg38 support.");
		changeLog(2018,  3, 29, "Removed '3exons' flag.");
		changeLog(2016, 12, 20, "Added support for spliced RNA reads (relevant e.g. for insert size)");
	}

	virtual void main()
	{
		//init
		QString roi_file = getInfile("roi");
		bool wgs = getFlag("wgs");
		bool rna = getFlag("rna");
		QString in = getInfile("in");
		QString ref_file = getInfile("ref");
		if (ref_file=="") ref_file = Settings::string("reference_genome", true);
		if (ref_file=="") THROW(CommandLineParsingException, "Reference genome FASTA unset in both command-line and settings.ini file!");
		bool cfdna = getFlag("cfdna");
		int min_mapq = getInt("min_mapq");
		bool debug = getFlag("debug");
		bool single_end = getFlag("single_end");
		int threads = getInt("threads");
		if (threads<1) THROW(CommandLineParsingException, "The number of threads must be positive!");
		QTextStream debug_stream(stdout);

		// check that just one of roi_file, wgs, rna is set
		int parameters_set =  (roi_file!="" ? 1 : 0) +  wgs + rna;
		if (parameters_set!=1)
		{
			THROW(CommandLineParsingException, "You have to use exactly one of the parameters 'roi', 'wgs', or 'rna' !");
		}
		if (cfdna && (roi_file == ""))
		{
			 THROW(CommandLineParsingException, "The flag 'cfdna' can only be used with parameter 'roi'!");
		}

		//FASTQ QC
        QElapsedTimer timer;
		timer.start();
		QString read_qc = getOutfile("read_qc").trimmed();
		if (!read_qc.isEmpty())
		{
			StatisticsReads stats = StatisticsReads::fromBam(in, ref_file, single_end, threads);
			QCCollection metrics_raw_data = stats.getResult();
			metrics_raw_data.storeToQCML(read_qc, QStringList() << in, "");
            if (debug) debug_stream << "Performing raw read QC took: " << Helper::elapsedTime(timer) << Qt::endl;
		}

		//perform main QC
		timer.restart();
		QStringList parameters;
		QCCollection metrics;
		if (wgs)
		{
			QString build = getEnum("build");
			if (build=="non_human")
			{
				metrics = Statistics::mapping(in, ref_file, min_mapq);
			}
			else
			{
				QString qc_region = QString("://resources/hg38_440_omim_genes.bed");
				metrics = Statistics::mapping_wgs(in, qc_region, min_mapq, ref_file);
			}

			//parameters
			parameters << "-wgs";
		}
		else if(rna)
		{
			metrics = Statistics::mapping(in, ref_file, min_mapq);

			//parameters
			parameters << "-rna";
		}
		else
		{
			//load ROI
			BedFile roi;
			roi.load(roi_file);
			roi.merge();

			//calculate metrics
			metrics = Statistics::mapping(roi, in, ref_file, min_mapq, cfdna);

			//parameters
			parameters << "-roi" << QFileInfo(roi_file).fileName();
			if (cfdna) parameters << "-cfdna";
		}
        if (debug) debug_stream << "Performing main QC took: " << Helper::elapsedTime(timer) << Qt::endl;

		//sample contamination
		timer.restart();
		QCCollection metrics_cont;
		if (!getFlag("no_cont") && getEnum("build") != "non_human")
		{
			metrics_cont = Statistics::contamination(in, ref_file, roi_file, debug, 20, 50, single_end);
            if (debug) debug_stream << "Performing contamination check took: " << Helper::elapsedTime(timer) << Qt::endl;
		}

		//somatic
		timer.restart();
		QString somatic_custom_roi_file = getInfile("somatic_custom_bed");
		if(somatic_custom_roi_file != "")
		{
			BedFile custom_bed;
			custom_bed.load(somatic_custom_roi_file);
			custom_bed.merge();
			QCCollection custom_depths = Statistics::somaticCustomDepth(custom_bed, in, ref_file, min_mapq);
			metrics.insert(custom_depths);
			parameters << "-somatic_custom_bed " + somatic_custom_roi_file;
            if (debug) debug_stream << "Performing somatic special QC took: " << Helper::elapsedTime(timer) << Qt::endl;
		}

		//post-processing single_end
		if (single_end)
		{
			parameters << "-single_end";
		}

		//store output
		QString out = getOutfile("out");
		if (getFlag("txt"))
		{
			QStringList output;
			metrics.appendToStringList(output);
			output << "";
			metrics_cont.appendToStringList(output);
			Helper::storeTextFile(Helper::openFileForWriting(out, true), output);
		}
		else
		{
			metrics.insert(metrics_cont);
			metrics.storeToQCML(out, QStringList() << in, parameters.join(" "));
		}
	}
};

#include "main.moc"

int main(int argc, char *argv[])
{
	ConcreteTool tool(argc, argv);
	return tool.execute();
}
