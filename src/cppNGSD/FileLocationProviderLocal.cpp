#include "FileLocationProviderLocal.h"
#include "NGSD.h"
#include <QDir>

FileLocationProviderLocal::FileLocationProviderLocal(QString gsvar_file, const SampleHeaderInfo& header_info, AnalysisType analysis_type)
	: ps_(QFileInfo(gsvar_file).baseName())
	, ps_folder_(QFileInfo(gsvar_file).absolutePath() + "/")
	, header_info_(header_info)
	, analysis_type_(analysis_type)
{
	if (ps_.isEmpty()) THROW(ArgumentException, "Could not determine processed sample name from GSvar file '"+gsvar_file+"!");
	if (ps_.isEmpty()) THROW(ArgumentException, "Could not determine processed folder name from GSvar file '"+gsvar_file+"!");
	if (header_info_.isEmpty()) THROW(ArgumentException, "Header information has not been specified!");
}

bool FileLocationProviderLocal::isLocal() const
{
	return true;
}

FileLocation FileLocationProviderLocal::getAnalysisVcf() const
{
	QString file = ps_folder_ + ps_ + "_var_annotated.vcf.gz";

	return FileLocation{ps_, PathType::VCF, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getAnalysisSvFile() const
{
	QString file = ps_folder_ + ps_ + "_var_structural_variants.bedpe";
	if(!QFile::exists(file))
	{
		//Fallback to support old manta file name:
		file = ps_folder_ + ps_ + "_manta_var_structural.bedpe";
	}

	return FileLocation{ps_, PathType::STRUCTURAL_VARIANTS, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getAnalysisCnvFile() const
{
	QString base = ps_folder_ + ps_;

	if (analysis_type_==SOMATIC_SINGLESAMPLE || analysis_type_==SOMATIC_PAIR)
	{
		QString file = base	+ "_clincnv.tsv";
		return FileLocation{ps_, PathType::COPY_NUMBER_CALLS, file, QFile::exists(file)};
	}
	else
	{
		QString file = base	+ "_cnvs_clincnv.tsv";
		return FileLocation{ps_, PathType::COPY_NUMBER_CALLS, file, QFile::exists(file)};
	}
}

FileLocation FileLocationProviderLocal::getAnalysisMosaicCnvFile() const
{
	QString file = ps_folder_ + ps_ + "_mosaic_cnvs.tsv";

	return FileLocation{ps_, PathType::COPY_NUMBER_CALLS_MOSAIC, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getAnalysisUpdFile() const
{
	if (analysis_type_!=GERMLINE_TRIO) return FileLocation();

	QString file = ps_folder_ + ps_ + "_upd.tsv";

	return FileLocation(ps_, PathType::UPD, file, QFile::exists(file));
}

FileLocation FileLocationProviderLocal::getRepeatExpansionImage(QString locus) const
{
	QString file = ps_folder_ + "repeat_expansions" + "/" + ps_  + "_repeats_expansionhunter_" + locus + ".svg";
	if(!QFile::exists(file))
	{
		//Fallback to support generic (e.g. straglr) file name:
		file = ps_folder_ + "repeat_expansions" + "/" + ps_  + "_repeats_" + locus + ".svg";
	}
	return FileLocation(ps_, PathType::REPEAT_EXPANSION_IMAGE, file, QFile::exists(file));
}

FileLocation FileLocationProviderLocal::getRepeatExpansionHistogram(QString locus) const
{
	QString file = ps_folder_ + "repeat_expansions" + "/" + ps_  + "_repeats_" + locus + "_hist.svg";
	return FileLocation(ps_, PathType::REPEAT_EXPANSION_HISTOGRAM, file, QFile::exists(file));
}

FileLocationList FileLocationProviderLocal::getQcFiles() const
{
	FileLocationList output;

	QStringList qc_files = Helper::findFiles(ps_folder_, "*.qcML", false);
	foreach(const QString& qc_file, qc_files)
	{
		FileLocation file = FileLocation{ps_, PathType::QC, qc_file, true};
		addToList(file, output);
	}

	return output;
}

FileLocation FileLocationProviderLocal::getMethylationFile() const
{
	QString file = ps_folder_ + ps_ + "_var_methylation.tsv";

	return FileLocation{ps_, PathType::METHYLATION, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getMethylationImage(QString locus) const
{
	QString file = ps_folder_ + "methylartist" + "/" + ps_  + "_" + locus + ".png";

	return FileLocation(ps_, PathType::METHYLATION_IMAGE, file, QFile::exists(file));
}

FileLocation FileLocationProviderLocal::getMethylationCohortImage(QString locus) const
{
	QString file = ps_folder_ + "methylartist" + "/" + ps_  + "_" + locus + "_cohort.png";

	return FileLocation(ps_, PathType::METHYLATION_COHORT_IMAGE, file, QFile::exists(file));
}

FileLocation FileLocationProviderLocal::getMethylationTrackFile() const
{
	QString file = ps_folder_ + ps_ + "_modkit_track.bed.gz";
	return FileLocation{ps_, PathType::METHYLATION_TRACK, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getMethylationTrackFileHP1() const
{
	QString file = ps_folder_ + ps_ + "_modkit_track_hp1.bed.gz";
	return FileLocation{ps_, PathType::METHYLATION_TRACK_HP1, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getMethylationTrackFileHP2() const
{
	QString file = ps_folder_ + ps_ + "_modkit_track_hp2.bed.gz";
	return FileLocation{ps_, PathType::METHYLATION_TRACK_HP2, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getPhasingTrackFile() const
{
	QString file = ps_folder_  + ps_  + "_phasing_track.bed";

	return FileLocation(ps_, PathType::PHASING_TRACK, file, QFile::exists(file));
}

FileLocation FileLocationProviderLocal::getEpigenFile() const
{
	QString file = ps_folder_  + ps_  + "_epigen.tsv";

	return FileLocation(ps_, PathType::EPIGEN, file, QFile::exists(file));
}

void FileLocationProviderLocal::addToList(const FileLocation& loc, FileLocationList& list, bool add_if_missing)
{
	bool exists = QFile::exists(loc.filename);
	if (exists)
	{
		list << loc;
		list.last().exists = true;
	}
	else if(add_if_missing)
	{
		list << loc;
		list.last().exists = false;
	}
}

FileLocationList FileLocationProviderLocal::getBamFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::BAM, loc.value + ".bam", false};
        if (QFile::exists(loc.value + ".cram")) file.filename = loc.value + ".cram";
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getViralBamFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::VIRAL_BAM, loc.value + "_viral.bam", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getCnvCoverageFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::COPY_NUMBER_RAW_DATA, loc.value + "_cnvs_clincnv.seg", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getBafFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::BAF, loc.value + "_bafs.igv", false};
		addToList(file, output, return_if_missing);
	}

	if (analysis_type_==SOMATIC_PAIR)
	{
		QString file = ps_folder_ + ps_ + "_bafs.igv";
		addToList( FileLocation{ps_ + " (somatic)", PathType::BAF, file, QFile::exists(file)}, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getMantaEvidenceFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		QString folder = loc.value.left(loc.value.length()-loc.key.length());

		FileLocation file = FileLocation{loc.key, PathType::MANTA_EVIDENCE, folder + "manta_evid/" + loc.key + "_manta_evidence.bam", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getMRJDEvidenceFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		QString folder = loc.value.left(loc.value.length()-loc.key.length());

		FileLocation file = FileLocation{loc.key, PathType::MRJD_EVIDENCE, folder + "mrjd/" + loc.key + "_mrjd_remapping.cram", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getCircosPlotFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::CIRCOS_PLOT, loc.value + "_circos.png", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getExpressionFiles(bool return_if_missing) const
{
	FileLocationList output;
	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::EXPRESSION, loc.value + "_expr.tsv", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getExonExpressionFiles(bool return_if_missing) const
{
	FileLocationList output;
	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::EXPRESSION, loc.value + "_expr_exon.tsv", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getVcfFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::VCF, loc.value + "_var_annotated.vcf.gz", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getRepeatExpansionFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::REPEAT_EXPANSIONS, loc.value + "_repeats_expansionhunter.vcf", false};
		if(!QFile::exists(file.filename)) file = FileLocation{loc.key, PathType::REPEAT_EXPANSIONS, loc.value + "_repeats.vcf", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getPrsFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::PRS, loc.value + "_prs.tsv", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getLowCoverageFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		QString folder = loc.value.left(loc.value.length()-loc.key.length());

		QStringList beds = Helper::findFiles(folder, "*_lowcov.bed", false);
		foreach(const QString& bed, beds)
		{
			FileLocation file = FileLocation{loc.key, PathType::LOWCOV_BED, bed, true};
			addToList(file, output, return_if_missing);
		}
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getSomaticLowCoverageFiles(bool return_if_missing) const
{
	if (analysis_type_!=SOMATIC_SINGLESAMPLE && analysis_type_!=SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticLowCoverageFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	FileLocationList output;

	QStringList beds = Helper::findFiles(ps_folder_, "*_lowcov.bed", false);

	foreach(QString bed_file, beds)
	{
		FileLocation file = FileLocation(ps_, PathType::LOWCOV_BED, bed_file, QFile::exists(bed_file));
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getParaphaseEvidenceFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		QString folder = loc.value.left(loc.value.length()-loc.key.length());

		FileLocation file = FileLocation{loc.key, PathType::PARAPHASE_EVIDENCE, folder + "paraphase/" + loc.key + ".paraphase.bam", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocationList FileLocationProviderLocal::getCopyNumberCallFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::COPY_NUMBER_CALLS, loc.value + "_cnvs_clincnv.tsv", false};
		addToList(file, output, return_if_missing);
	}
	return output;
}

FileLocationList FileLocationProviderLocal::getRohFiles(bool return_if_missing) const
{
	FileLocationList output;

	foreach(const KeyValuePair& loc, getBaseLocations())
	{
		FileLocation file = FileLocation{loc.key, PathType::ROH, loc.value + "_rohs.tsv", false};
		addToList(file, output, return_if_missing);
	}

	return output;
}

FileLocation FileLocationProviderLocal::getSomaticCnvCoverageFile() const
{
    if (analysis_type_!=SOMATIC_SINGLESAMPLE && analysis_type_!=SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticCnvCoverageFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

    QString file;
    if (analysis_type_ == SOMATIC_SINGLESAMPLE)
    {
        file = ps_folder_ + ps_ + "_clincnv.seg";
    }
    else
    {
        file = ps_folder_ + ps_ + + "_cov.seg";
    }

    return FileLocation{ps_ + " (coverage)", PathType::COPY_NUMBER_RAW_DATA, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSomaticCnvCallFile() const
{
    if (analysis_type_!=SOMATIC_SINGLESAMPLE && analysis_type_!=SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticCnvCallFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

    QString file;
    if (analysis_type_ == SOMATIC_SINGLESAMPLE)
    {
        file = ps_folder_ + ps_ + + "_clincnv_cnvs.seg";
    }
    else
    {
        file = ps_folder_ + ps_ + + "_cnvs.seg";
    }

    return FileLocation{ps_ + " (copy number)", PathType::CNV_RAW_DATA_CALL_REGIONS, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSomaticLowCoverageFile() const
{
	if (analysis_type_!=SOMATIC_SINGLESAMPLE && analysis_type_!=SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticLowCoverageFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	QString file = ps_folder_ + ps_ + "_stat_lowcov.bed";

	return FileLocation{ps_, PathType::LOWCOV_BED, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSomaticMsiFile() const
{
	if (analysis_type_!=SOMATIC_SINGLESAMPLE && analysis_type_!=SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticMsiFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	QString file = ps_folder_ + ps_ + "_msi.tsv";

	return FileLocation{ps_, PathType::MSI, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSomaticIgvScreenshotFile() const
{
	if (analysis_type_ != SOMATIC_SINGLESAMPLE && analysis_type_ != SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticIgvScreenshotFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	QString file = ps_folder_ + ps_ + "_igv_screenshot.png";

	return FileLocation{ps_, PathType::IGV_SCREENSHOT, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSomaticCfdnaCandidateFile() const
{
	if (analysis_type_ != SOMATIC_SINGLESAMPLE && analysis_type_ != SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticCfdnaCandidateFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	QString file = ps_folder_ + ps_ + "_cfDNA_candidates" + "/" + "monitoring.vcf";

	return FileLocation{ps_, PathType::CFDNA_CANDIDATES, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSignatureSbsFile() const
{
	if (analysis_type_ != SOMATIC_SINGLESAMPLE && analysis_type_ != SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticCfdnaCandidateFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	QString file = ps_folder_ + "snv_signatures" + "/" + "De_Novo_map_to_COSMIC_SBS96.csv";
	if (!QFile::exists(file)) file = file.left(file.length()-4) + ".tsv"; //fallback to new TSV format

	return FileLocation{ps_, PathType::SIGNATURE_SBS, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSignatureIdFile() const
{
	if (analysis_type_ != SOMATIC_SINGLESAMPLE && analysis_type_ != SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticCfdnaCandidateFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	QString file = ps_folder_ + "snv_signatures" + "/" + "De_Novo_map_to_COSMIC_ID83.csv";
	if (!QFile::exists(file)) file = file.left(file.length()-4) + ".tsv"; //fallback to new TSV format

	return FileLocation{ps_, PathType::SIGNATURE_ID, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSignatureDbsFile() const
{
	if (analysis_type_ != SOMATIC_SINGLESAMPLE && analysis_type_ != SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticCfdnaCandidateFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	QString file = ps_folder_ + "snv_signatures" + "/" + "De_Novo_map_to_COSMIC_DBS78.csv";
	if (!QFile::exists(file)) file = file.left(file.length()-4) + ".tsv"; //fallback to new TSV format

	return FileLocation{ps_, PathType::SIGNATURE_DBS, file, QFile::exists(file)};
}

FileLocation FileLocationProviderLocal::getSignatureCnvFile() const
{
	if (analysis_type_ != SOMATIC_SINGLESAMPLE && analysis_type_ != SOMATIC_PAIR) THROW(ProgrammingException, "Invalid call of getSomaticCfdnaCandidateFile() on variant list type " + analysisTypeToString(analysis_type_) + "!");

	QString file = ps_folder_ + "cnv_signatures" + "/" + "De_Novo_map_to_COSMIC_CNV48.csv";
	if (!QFile::exists(file)) file = file.left(file.length()-4) + ".tsv"; //fallback to new TSV format

	return FileLocation{ps_, PathType::CFDNA_CANDIDATES, file, QFile::exists(file)};
}

QString FileLocationProviderLocal::getProjectPath() const
{
	QDir directory(ps_folder_);
	directory.cdUp();
	return directory.absolutePath();
}

QList<KeyValuePair> FileLocationProviderLocal::getBaseLocations() const
{
    QList<KeyValuePair> output;

    if (analysis_type_==GERMLINE_SINGLESAMPLE || analysis_type_==CFDNA)
    {
        QString id = header_info_.begin()->name;
		output << KeyValuePair(id, ps_folder_ + id);
    }
    else if (analysis_type_==GERMLINE_TRIO || analysis_type_==GERMLINE_MULTISAMPLE || analysis_type_==SOMATIC_PAIR || analysis_type_==SOMATIC_SINGLESAMPLE)
    {
        QString project_folder = getProjectPath();

        foreach(const SampleInfo& info, header_info_)
        {
			if (NGSD::isAvailable())
			{
				try
				{
					NGSD db;
					QString id = db.processedSampleId(info.name, false);
					QString sample_path = db.processedSamplePath(id, PathType::SAMPLE_FOLDER);
					output << KeyValuePair(info.name, sample_path + info.name);
					continue;
				}
				catch (...)
				{
					// We fall back to the standard behaviour, if the sample cannot be found
				}
				output << KeyValuePair(info.name, project_folder + "/Sample_" + info.name + "/" + info.name);
			}
			else
			{
				output << KeyValuePair(info.name, project_folder + "/Sample_" + info.name + "/" + info.name);
			}


        }
    }
    else
    {
        THROW(ProgrammingException, "Cannot handle unknown analysis type");
    }

    return output;
}
