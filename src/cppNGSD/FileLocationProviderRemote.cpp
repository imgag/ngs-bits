#include "FileLocationProviderRemote.h"
#include "ApiCaller.h"
#include <QJsonDocument>

FileLocationProviderRemote::FileLocationProviderRemote(QString gsvarfile_url)
	: folder_id_()
{
	//extract folder ID from URL - URL example: https://gsvar.img.med.uni-tuebingen.de:8443/v1/temp/32f2535a-7176-4aa4-b19e-2e1728de5178/NA12878_58.GSvar?token=c9c85076-600c-4363-96e5-f57a2270c92f
	QStringList url_parts = gsvarfile_url.split("/");
	if (url_parts.size()<2) THROW(ArgumentException, "Could not determined folder ID, as GSvar file URL is malformed: "+gsvarfile_url);
	folder_id_ = url_parts[url_parts.size()-2].trimmed().toUtf8();
}

bool FileLocationProviderRemote::isLocal() const
{
	return false;
}

FileLocation FileLocationProviderRemote::getAnalysisVcf() const
{
	return getOneFileLocationByType(PathType::VCF, "");
}

FileLocation FileLocationProviderRemote::getAnalysisSvFile() const
{
	return getOneFileLocationByType(PathType::STRUCTURAL_VARIANTS, "");
}

FileLocation FileLocationProviderRemote::getAnalysisCnvFile() const
{
	return getOneFileLocationByType(PathType::COPY_NUMBER_CALLS, "");
}

FileLocation FileLocationProviderRemote::getAnalysisMosaicCnvFile() const
{
	return getOneFileLocationByType(PathType::COPY_NUMBER_CALLS_MOSAIC, "");
}

FileLocation FileLocationProviderRemote::getAnalysisUpdFile() const
{
	return getOneFileLocationByType(PathType::UPD, "");
}

FileLocation FileLocationProviderRemote::getRepeatExpansionImage(QString locus) const
{
	return getOneFileLocationByType(PathType::REPEAT_EXPANSION_IMAGE, locus);
}

FileLocation FileLocationProviderRemote::getRepeatExpansionHistogram(QString locus) const
{
	return getOneFileLocationByType(PathType::REPEAT_EXPANSION_HISTOGRAM, locus);
}

FileLocationList FileLocationProviderRemote::getQcFiles() const
{
	return getFileLocationsByType(PathType::QC, false);
}

FileLocation FileLocationProviderRemote::getMethylationFile() const
{
	return getOneFileLocationByType(PathType::METHYLATION, "");
}

FileLocation FileLocationProviderRemote::getMethylationImage(QString locus) const
{
	return getOneFileLocationByType(PathType::METHYLATION_IMAGE, locus);
}

FileLocation FileLocationProviderRemote::getMethylationCohortImage(QString locus) const
{
	return getOneFileLocationByType(PathType::METHYLATION_COHORT_IMAGE, locus);
}

FileLocation FileLocationProviderRemote::getMethylationTrackFile() const
{
	return getOneFileLocationByType(PathType::METHYLATION_TRACK, "");
}

FileLocation FileLocationProviderRemote::getMethylationTrackFileHP1() const
{
	return getOneFileLocationByType(PathType::METHYLATION_TRACK_HP1, "");
}

FileLocation FileLocationProviderRemote::getMethylationTrackFileHP2() const
{
	return getOneFileLocationByType(PathType::METHYLATION_TRACK_HP2, "");
}

FileLocation FileLocationProviderRemote::getPhasingTrackFile() const
{
	return getOneFileLocationByType(PathType::PHASING_TRACK, "");
}

FileLocation FileLocationProviderRemote::getEpigenFile() const
{
	return getOneFileLocationByType(PathType::EPIGEN, "");
}

FileLocationList FileLocationProviderRemote::getFileLocationsByType(PathType type, bool return_if_missing) const
{
	RequestUrlParams params;
	params.insert("ps_url_id", folder_id_);
	params.insert("type", FileLocation::typeToString(type).toUtf8());
	params.insert("multiple_files", "1");
	params.insert("return_if_missing", (return_if_missing ? "1" : "0"));
	QByteArray reply = ApiCaller().get("file_location", params, HttpHeaders(), true, false, true);

	QJsonDocument json_doc = QJsonDocument::fromJson(reply);
	QJsonArray file_list = json_doc.array();

	return mapJsonArrayToFileLocationList(file_list, return_if_missing);
}

FileLocation FileLocationProviderRemote::getOneFileLocationByType(PathType type, QString locus) const
{
	RequestUrlParams params;
	params.insert("ps_url_id", folder_id_);
	params.insert("type", FileLocation::typeToString(type).toUtf8());
	params.insert("multiple_files", "0");
	if (!locus.isEmpty()) params.insert("locus", locus.toUtf8());
	QByteArray reply = ApiCaller().get("file_location", params, HttpHeaders(), true, false, true);

	QJsonDocument json_doc = QJsonDocument::fromJson(reply);
	QJsonArray file_list = json_doc.array();
	QJsonObject file_object;
	if (!file_list.isEmpty()) file_object = file_list[0].toObject();

	if (file_object.isEmpty())
	{
		THROW(Exception, "Could not find file info: " + FileLocation::typeToString(type));
	}

	return mapJsonObjectToFileLocation(file_object);
}

FileLocation FileLocationProviderRemote::mapJsonObjectToFileLocation(QJsonObject obj) const
{
    if (!obj.contains("id"))
    {
        THROW(ProgrammingException, "FileLocation object is invalid: 'id' field is missing");
    }
    else if (!obj.contains("type"))
    {
        THROW(ProgrammingException, "FileLocation object is invalid: 'type' field is missing");
    }
    else if (!obj.contains("filename"))
    {
        THROW(ProgrammingException, "FileLocation object is invalid: 'filename' field is missing");
	}
	else if (!obj.contains("modified"))
	{
		THROW(ProgrammingException, "FileLocation object is invalid: 'modified' field is missing");
	}
    else if (!obj.contains("exists"))
    {
        THROW(ProgrammingException, "FileLocation object is invalid: 'exists' field is missing");
    }

    QString modified = obj.value("modified").toString();
    return FileLocation {
		obj.value("id").toString(),
		FileLocation::stringToType(obj.value("type").toString()),
        obj.value("filename").toString(),
        FileLocation::stringToModified(modified),
		obj.value("exists").toBool()
	};
}

FileLocationList FileLocationProviderRemote::mapJsonArrayToFileLocationList(QJsonArray array, bool return_if_missing) const
{
	FileLocationList output {};
	for (int i = 0; i < array.count(); ++i)
	{
		FileLocation loc = mapJsonObjectToFileLocation(array[i].toObject());
		if (loc.exists || return_if_missing)
		{
			output.append(loc);
		}
	}
	return output;
}

FileLocationList FileLocationProviderRemote::getBamFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::BAM, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getViralBamFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::VIRAL_BAM, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getCnvCoverageFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::COPY_NUMBER_RAW_DATA, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getBafFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::BAF, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getMantaEvidenceFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::MANTA_EVIDENCE, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getMRJDEvidenceFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::MRJD_EVIDENCE, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getCircosPlotFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::CIRCOS_PLOT, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getExpressionFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::EXPRESSION, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getExonExpressionFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::EXPRESSION_EXON, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getVcfFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::VCF, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getRepeatExpansionFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::REPEAT_EXPANSIONS, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getPrsFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::PRS, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getLowCoverageFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::LOWCOV_BED, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getCopyNumberCallFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::COPY_NUMBER_CALLS, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getRohFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::ROH, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getSomaticLowCoverageFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::LOWCOV_BED, return_if_missing);
}

FileLocationList FileLocationProviderRemote::getParaphaseEvidenceFiles(bool return_if_missing) const
{
	return getFileLocationsByType(PathType::PARAPHASE_EVIDENCE, return_if_missing);
}

FileLocation FileLocationProviderRemote::getSomaticCnvCoverageFile() const
{
	return getOneFileLocationByType(PathType::COPY_NUMBER_RAW_DATA, "");
}

FileLocation FileLocationProviderRemote::getSomaticCnvCallFile() const
{
	return getOneFileLocationByType(PathType::CNV_RAW_DATA_CALL_REGIONS, "");
}

FileLocation FileLocationProviderRemote::getSomaticLowCoverageFile() const
{
	return getOneFileLocationByType(PathType::LOWCOV_BED, "");
}

FileLocation FileLocationProviderRemote::getSomaticMsiFile() const
{
	return getOneFileLocationByType(PathType::MSI, "");
}

FileLocation FileLocationProviderRemote::getSomaticIgvScreenshotFile() const
{
	return getOneFileLocationByType(PathType::IGV_SCREENSHOT, "");
}

FileLocation FileLocationProviderRemote::getSomaticCfdnaCandidateFile() const
{
	return getOneFileLocationByType(PathType::CFDNA_CANDIDATES, "");
}

FileLocation FileLocationProviderRemote::getSignatureSbsFile() const
{
	return getOneFileLocationByType(PathType::SIGNATURE_SBS, "");
}

FileLocation FileLocationProviderRemote::getSignatureIdFile() const
{
	return getOneFileLocationByType(PathType::SIGNATURE_ID, "");
}

FileLocation FileLocationProviderRemote::getSignatureDbsFile() const
{
	return getOneFileLocationByType(PathType::SIGNATURE_DBS, "");
}

FileLocation FileLocationProviderRemote::getSignatureCnvFile() const
{
	return getOneFileLocationByType(PathType::SIGNATURE_CNV, "");
}





