#ifndef GSVARHELPER_H
#define GSVARHELPER_H

#include "GeneSet.h"
#include "BedFile.h"
#include "QcRuleMatcher.h"
#include "VariantList.h"
#include "GenomeBuild.h"
#include "NGSD.h"
#include <QTableWidgetItem>
#include <QLabel>

///Helper class for GSvar (singleton)
class GSvarHelper
{
public:
	//Returns imprinting genes.
	static const GeneSet& impritingGenes();
	//Returns genes with no evidence of haploinsufficiency.
	static const GeneSet& hi0Genes();
	//Returns genes that have one or more pseudogenes.
	static const GeneSet& genesWithPseudogene();
	//Returns gene to relevant transcripts map (note: transcript names do not contain version numbers). The data is cached!
	static const QMap<QByteArray, QByteArrayList>& relevantTranscripts(bool reload_preferred_transcripts=false);
    //Returns a list of special regions that are to be added to sub-panel designs for a given gene
	static const QMap<QByteArray, QList<BedLine>>& specialRegions();

	//Returns the application base name - path and filename
	static QString applicationBaseName();
	//Returns the genome build used by GSvar.
	static GenomeBuild build();
	//Returns the genome build used by GSvar.
	static QString buildAsString(bool grch=false);

	//colors imprinting, epi-signature, pseudogene and non-haploinsufficiency genes.
	static void colorGeneItem(QTableWidgetItem* item, const GeneSet& genes);
	//colors QC metric item background. Returns if the item was assigned a background color.
	static void colorQcItem(QTableWidgetItem* item, const QString& qc_class);

	//limit QLabel to certain number of lines
	static void limitLines(QLabel* label, QString text, int max_lines=15);

	//Lift-over region from GRCh37 to GRCh38 (or the other way). Throws ArgumentException if conversion not possible.
	static BedLine liftOver(const Chromosome& chr, int start, int end, bool hg19_to_hg38);
	//Lift-over variant from GRCh37 to GRCh38 (or the other way). Throws ArgumentException if conversion not possible.
	static Variant liftOverVariant(const Variant& v, bool hg19_to_hg38);

	//Returns gnomAD link for a variant
	static QString gnomADLink(const Variant& v, bool open_in_v4=true);
	//Returns All of Us link for a variant
	static QString allOfUsLink(const Variant& v);
	//Returns ClinVar search link for a variant
	static QString clinVarSearchLink(const Variant& v);

	///Returns a the local target region folder where tempory target regions and gene lists can be stored for IGV.
	static QString localRoiFolder();
	///Returns a the local log folder where tempory log files can be stored for opening in a text editor.
	static QString localLogFolder();
	///Returns a the local log folder where tempory qcML files can be stored for opening in the browser.
	static QString localQcFolder();

	//Queue the analysis of samples
	static bool queueSampleAnalysis(AnalysisType type, const QList<AnalysisJobSample>& samples, QWidget* parent = 0);

	//returns a warning message if genes with 'indikationsspezifische Abrechnung' are contained
	static QString specialGenes(const GeneSet& genes);

	//Returns a table struct containing all related cfDNA variant info for a given tumor sample
	static CfdnaDiseaseCourseTable cfdnaTable(const QString& tumor_ps_name, QStringList& errors, bool throw_if_fails=true);

	//Returns the coding and splicing entry (and genes through GeneSet reference) for a given variant
	static QList<QStringList> annotateCodingAndSplicing(const VcfLine& variant, GeneSet& genes, bool add_flags=true, int offset=5000);

    //Returns a path for the settings file (Windows or Unix format), by substituting a placeholder with the current app path
    static QString appPathForTemplate(QString path);

	//Updates phenotype history with new phenotype list
	static void updatePhenotypeHistory(const PhenotypeList& phenos);
	//Returns phenotype history
	static const QList<PhenotypeList>& phenotypeHistory();

	//Updates ROI history
	static void updateRoiHistory(QString name);
	//Returns ROI history
	static const QStringList& roiHistory();

	//Returns a QC rule matcher
	static QcRuleMatcher qcRuleMatcher();

	//Automatically set quality. Returns a human-readable summary of the qualities set.
	static QString setQuality(QStringList ps_ngsd_ids);

	//Creates an entry in the Windows registry to start GSvar using a URL like gsvar://load/processed_sample_id
	static bool registerGSvarUrlScheme();

protected:
	GSvarHelper();
	static GSvarHelper& instance();

	QList<PhenotypeList> history_pheno;
	QStringList history_roi;
};

#endif // GSVARHELPER_H
