#ifndef FILELOCATIONPROVIDERLOCAL_H
#define FILELOCATIONPROVIDERLOCAL_H

#include "cppNGSD_global.h"
#include "FileLocationProvider.h"
#include "KeyValuePair.h"

//File location provider for GSvar files located on in the file system, i.e. not located on the GSvar server
class CPPNGSDSHARED_EXPORT FileLocationProviderLocal
	: virtual public FileLocationProvider
{
public:
	FileLocationProviderLocal(QString gsvar_file, const SampleHeaderInfo& header_info, AnalysisType analysis_type);
	virtual ~FileLocationProviderLocal() {}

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

	FileLocationList getVcfFiles(bool return_if_missing) const override;
	FileLocationList getBamFiles(bool return_if_missing) const override;
	FileLocationList getViralBamFiles(bool return_if_missing) const override;
	FileLocationList getCnvCoverageFiles(bool return_if_missing) const override;
	FileLocationList getBafFiles(bool return_if_missing) const override;
	FileLocationList getMantaEvidenceFiles(bool return_if_missing) const override;
	FileLocationList getMRJDEvidenceFiles(bool return_if_missing) const override;
	FileLocationList getCircosPlotFiles(bool return_if_missing) const override;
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
	static void addToList(const FileLocation& loc, FileLocationList& list, bool add_if_missing=true); //Make add_if_missing mandatory when all

	//Returns base location for sample-specific files, i.e. the GSvar file name without extension. From the base locations other file names can be generated.
	QList<KeyValuePair> getBaseLocations() const;

	//Returns the project path , i.e. the parent directory of the analysis path
	QString getProjectPath() const;

protected:
	QString ps_;
	QString ps_folder_;
	SampleHeaderInfo header_info_;
	AnalysisType analysis_type_;
};

#endif // FILELOCATIONPROVIDERLOCAL_H
