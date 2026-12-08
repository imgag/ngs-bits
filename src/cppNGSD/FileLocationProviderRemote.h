#ifndef FILELOCATIONPROVIDERREMOTE_H
#define FILELOCATIONPROVIDERREMOTE_H

#include "cppNGSD_global.h"
#include "FileLocationProvider.h"
#include <QJsonArray>
#include <QJsonObject>

//File location provider for GSvar files located on a GSvar server
class CPPNGSDSHARED_EXPORT FileLocationProviderRemote
	: virtual public FileLocationProvider
{
public:
	FileLocationProviderRemote(QString gsvarfile_url);
	virtual ~FileLocationProviderRemote() {}

	bool isLocal() const override;

	FileLocation getAnalysisVcf() const override;
	FileLocation getAnalysisSvFile() const override;
	FileLocation getAnalysisCnvFile() const override;
	FileLocation getAnalysisMosaicCnvFile() const override;
	FileLocation getAnalysisUpdFile() const override;
	FileLocation getRepeatExpansionImage(QString locus) const override;
	FileLocation getRepeatExpansionHistogram(QString locus) const override;
	FileLocationList getQcFiles() const override;
	FileLocation getMethylationFile() const override;
	FileLocation getMethylationImage(QString locus) const override;
	FileLocation getMethylationCohortImage(QString locus) const override;
	FileLocation getMethylationTrackFile() const override;
	FileLocation getMethylationTrackFileHP1() const override;
	FileLocation getMethylationTrackFileHP2() const override;
	FileLocation getPhasingTrackFile() const override;
	FileLocation getEpigenFile() const override;

	FileLocationList getBamFiles(bool return_if_missing) const override;
	FileLocationList getViralBamFiles(bool return_if_missing) const override;
	FileLocationList getCnvCoverageFiles(bool return_if_missing) const override;
	FileLocationList getBafFiles(bool return_if_missing) const override;
	FileLocationList getMantaEvidenceFiles(bool return_if_missing) const override;
	FileLocationList getMRJDEvidenceFiles(bool return_if_missing) const override;

	FileLocationList getCircosPlotFiles(bool return_if_missing) const override;
	FileLocationList getVcfFiles(bool return_if_missing) const override;
	FileLocationList getRepeatExpansionFiles(bool return_if_missing) const override;
	FileLocationList getPrsFiles(bool return_if_missing) const override;
	FileLocationList getLowCoverageFiles(bool return_if_missing) const override;
	FileLocationList getCopyNumberCallFiles(bool return_if_missing) const override;
	FileLocationList getRohFiles(bool return_if_missing) const override;
	FileLocationList getExpressionFiles(bool return_if_missing) const override;
	FileLocationList getExonExpressionFiles(bool return_if_missing) const override;
	FileLocationList getSomaticLowCoverageFiles(bool return_if_missing) const override;
	FileLocationList getParaphaseEvidenceFiles(bool return_if_missing) const override;


	FileLocation getSomaticCnvCoverageFile() const override;
	FileLocation getSomaticCnvCallFile() const override;
	FileLocation getSomaticLowCoverageFile() const override;
	FileLocation getSomaticMsiFile() const override;
	FileLocation getSomaticIgvScreenshotFile() const override;
	FileLocation getSomaticCfdnaCandidateFile() const override;
	FileLocation getSignatureSbsFile() const override;
	FileLocation getSignatureIdFile() const override;
	FileLocation getSignatureDbsFile() const override;
	FileLocation getSignatureCnvFile() const override;

private:
    FileLocationList getFileLocationsByType(PathType type, bool return_if_missing) const;
    FileLocation getOneFileLocationByType(PathType type, QString locus) const;
    FileLocation mapJsonObjectToFileLocation(QJsonObject obj) const;
	FileLocationList mapJsonArrayToFileLocationList(QJsonArray array, bool return_if_missing) const;

protected:
	QByteArray folder_id_;
};

#endif // FILELOCATIONPROVIDERSERVER_H

