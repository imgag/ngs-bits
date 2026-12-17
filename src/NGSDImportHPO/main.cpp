#include "ToolBase.h"
#include "NGSD.h"
#include "Exceptions.h"
#include "Helper.h"
#include "OntologyTermCollection.h"

class ConcreteTool
		: public ToolBase
{
	Q_OBJECT

public:
	ConcreteTool(int& argc, char *argv[])
		: ToolBase(argc, argv)
	{
	}

	//TODO Marc: support MONDO disease ontology, e.g. as fallback for G2P (it is also possible to map MONDO to OMIM)
	virtual void setup()
	{
		setDescription("Imports HPO terms and gene-phenotype relations into the NGSD.");
		addInfile("obo", "HPO ontology file from https://github.com/obophenotype/human-phenotype-ontology/releases/download/v2026-09-01/hp.obo", false);
		addInfile("anno", "HPO annotations file from https://github.com/obophenotype/human-phenotype-ontology/releases/download/v2026-09-01/phenotype_to_genes.txt", false);

		//optional
		addInfile("omim", "OMIM 'morbidmap.txt' file for additional disease-gene information, from https://omim.org/downloads/", true);
		addInfile("omim_genes", "OMIM 'mim2gene.txt' file for additional disease-gene information, from https://omim.org/downloads/", true);
		addInfile("clinvar", "ClinVar VCF file for additional disease-gene information. Download and unzip from https://ftp.ncbi.nlm.nih.gov/pub/clinvar/vcf_GRCh38/archive_2.0/2026/clinvar_20261108.vcf.gz", true);
		addInfile("hgmd", "HGMD phenbase file (Manually download 'hgmd_phenbase-2026.3.dump.gz').", true);
		addInfile("hpophen", "HPO 'phenotype.hpoa' file for additional phenotype-disease evidence information. Download from https://github.com/obophenotype/human-phenotype-ontology/releases/download/v2026-09-01/phenotype.hpoa", true);
		addInfile("gencc", "gencc 'gencc-submissions.tsv' file for additional disease-gene evidence information. (Manually download from https://search.thegencc.org/download).", true);
		addInfile("g2p", "DDG2P file for additional gene-disease-phenotype evidence information. Download from http://ftp.ebi.ac.uk/pub/databases/gene2phenotype/G2P_data_downloads/2026_10_28/allG2P_2026-10-28.csv.gz", true);
		addFlag("test", "Uses the test database instead of on the production database.");
		addFlag("force", "If set, overwrites old data.");
		addFlag("debug", "Enables debug output.");
		addString("debug_gene", "Enables debug output for a given gene.", true);

		changeLog(2026,  8, 26, "Fixed bug in OMIM parsing: false gene-disease associations were added.");
		changeLog(2026,  4, 17, "Updated to GenCC TSV (new format).");
		changeLog(2025,  9, 23, "Renamed '-decipher' to '-g2p' and adapted parser to new G2P format.");
		changeLog(2021, 12, 22, "Added support for GenCC and DECIPHER.");
		changeLog(2020,  7,  7, "Added support of HGMD gene-phenotype relations.");
		changeLog(2020,  3,  5, "Added support for new HPO annotation file.");
		changeLog(2020,  3,  9, "Added optimization for hpo-gene relations.");
		changeLog(2020,  3, 10, "Removed support for old HPO annotation file.");
		changeLog(2020,  7,  6, "Added support for HGMD phenbase file.");
	}

	/// simple sruct to keep a set of source databases
	struct SourceDetails
	{
		QList<PhenotypeSource> sources;
		QStringList original_evidence;
		QList<PhenotypeEvidenceLevel> translated_evidence;

		SourceDetails()
		{
			sources = QList<PhenotypeSource>();
		}

		SourceDetails(const QByteArray& s, const QByteArray& original_evi, PhenotypeEvidenceLevel translated_evi=PhenotypeEvidenceLevel::NA)
		{
			sources = QList<PhenotypeSource>();
			original_evidence = QStringList();
			translated_evidence = QList<PhenotypeEvidenceLevel>();

			sources.append(Phenotype::sourceFromString(s));
			original_evidence.append(QString(original_evi));
			translated_evidence.append(translated_evi);
		}

		bool contains(const PhenotypeSource& s)
		{
			return sources.contains(s);
		}

		bool contains(const QByteArray& s)
		{
			return sources.contains(Phenotype::sourceFromString(s));
		}

		bool contains(const QString& s)
		{
			return sources.contains(Phenotype::sourceFromString(s));
		}

		int getIndexOfSource(const PhenotypeSource& s)
		{
			return sources.indexOf(s);
		}

		void append(const PhenotypeSource& s,const QString& original_evi, PhenotypeEvidenceLevel translated_evi)
		{
			sources.append(s);
			original_evidence.append(original_evi);
			translated_evidence.append(translated_evi);
		}

		void append(const QByteArray& s, const QString& original_evi, PhenotypeEvidenceLevel translated_evi)
		{
			sources.append(Phenotype::sourceFromString(s));
			original_evidence.append(original_evi);
			translated_evidence.append(translated_evi);
		}

		void unite(const SourceDetails& second)
		{
			for (int i=0; i<second.sources.count(); i++)
			{
				if (contains(second.sources[i]))
				{
					int idx = getIndexOfSource(second.sources[i]);
					if ((int) second.translated_evidence[i] > (int) translated_evidence[idx])
					{
						original_evidence[idx] = second.original_evidence[i];
						translated_evidence[idx] = second.translated_evidence[i];
					}
				}
				else
				{
					append(second.sources[i], second.original_evidence[i], second.translated_evidence[i]);
				}
			}
		}

		QString toCsvString() const
		{
			QString s = "";

			for (int i=0; i<sources.count(); i++)
			{
				if (i == 0)
				{
					s= "(" + Phenotype::sourceToString(sources[i]) + ", " + original_evidence[i] + ", " + Phenotype::evidenceToString(translated_evidence[i]) + ")";
				}
				else
				{
					s += "; (" + Phenotype::sourceToString(sources[i]) + ", " + original_evidence[i] + ", " + Phenotype::evidenceToString(translated_evidence[i]) + ")";
				}
			}
			return s;
		}
	};

	// struct used to find the first instance of where a relation was parsed from. Only used for debugging and testing
	struct ExactSources
	{
		QString disease2gene;
		QString term2disease;
		QString term2gene;

		ExactSources():
		disease2gene("")
		, term2disease("")
		, term2gene("")
		{
		}

		ExactSources(const QString& disease2phenotype, const QString& phenotype2gene, const QString& term2gene):
		disease2gene(disease2phenotype)
		, term2disease(phenotype2gene)
		, term2gene(term2gene)
		{
		}

		void combine(const ExactSources& src)
		{
			if (disease2gene.length() == 0)
			{
				disease2gene = src.disease2gene;
			}

			if (term2disease.length() == 0)
			{
				term2disease = src.term2disease;
			}

			if (term2gene.length() == 0)
			{
				term2gene = src.term2gene;
			}
		}

		QString toString() const
		{
			return QString("Exact Sources: disease2gene \t  '%1', \t term2disease \t '%2', \t term2gene \t '%3'").arg(disease2gene, term2disease, term2gene);
		}
	};

	// struct to annotate a gene/disease/phenotype with a source db and an evidence strength
	struct AnnotatedItem
	{
		QByteArray item;
		SourceDetails src;
		PhenotypeEvidenceLevel evi;
		ExactSources exactSources; // for debuging and testing

		AnnotatedItem()
		{
		}

		AnnotatedItem(const QByteArray& item, const QByteArray& s, const QByteArray& original_evi, PhenotypeEvidenceLevel evi):
			item(item)
		  , evi(evi)
		{
			src = SourceDetails(s, original_evi, evi);
		}

		AnnotatedItem(const QByteArray& item, SourceDetails src, PhenotypeEvidenceLevel evi):
			item(item)
		  , src(src)
		  , evi(evi)
		{
		}

		AnnotatedItem(const QByteArray& item, SourceDetails src, PhenotypeEvidenceLevel evi, ExactSources exactSources):
			item(item)
		  , src(src)
		  , evi(evi)
		  , exactSources(exactSources)
		{
		}

		bool operator==(const AnnotatedItem& other)
		{
			return item == other.item;
		}
	};

	/// a QList of AnnotatedItems with some convenience insertion methods
	class AnnotatedList
	{
		public:
			void add(const QByteArray& item, const QByteArray& source, const QByteArray& original_evi, PhenotypeEvidenceLevel evidence=PhenotypeEvidenceLevel::NA, ExactSources exactSource=ExactSources())
			{
				add(item, SourceDetails(source, original_evi, evidence), evidence, exactSource);
			}

			void add(const QByteArray& item, SourceDetails source, PhenotypeEvidenceLevel evidence=PhenotypeEvidenceLevel::NA, ExactSources exactSource=ExactSources())
			{
				if (hash.contains(item))
				{
					AnnotatedItem& present_item = hash[item];
					present_item.src.unite(source);
					if ((int) present_item.evi < (int) evidence)
					{
						present_item.evi = evidence;
						present_item.exactSources.combine(exactSource);
					}

				}
				else
				{
					hash.insert(item, AnnotatedItem(item, source, evidence, exactSource));
				}
			}

			QList<AnnotatedItem> items() const
			{
				return hash.values();
			}

		protected:
			QMap<QByteArray, AnnotatedItem> hash; //QMap because the order is undefined otherwise the the tool test fails sometimes...

	};

	QHash<QByteArray, int> importHpoOntology(NGSD& db)
	{
		QTextStream out(stdout);

		//prepare SQL queries
		SqlQuery qi_obs = db.getQuery();
		qi_obs.prepare("INSERT INTO hpo_obsolete (hpo_id, name, definition, replaced_by) VALUES (:0, :1, :2, :3);");
		SqlQuery qi_term = db.getQuery();
		qi_term.prepare("INSERT INTO hpo_term (hpo_id, name, definition, synonyms) VALUES (:0, :1, :2, :3);");
		SqlQuery qi_parent = db.getQuery();
		qi_parent.prepare("INSERT INTO hpo_parent (parent, child) VALUES (:0, :1);");

		//import terms
		QHash<QByteArray, int> id2ngsd;
		OntologyTermCollection terms(getInfile("obo"), false);
		for (int i=0; i<terms.size(); ++i)
		{
			const OntologyTerm& term = terms.get(i);
			if (term.isObsolete()) continue;

			qi_term.bindValue(0, term.id());
			qi_term.bindValue(1, term.name());
			qi_term.bindValue(2, term.definition());
			qi_term.bindValue(3, term.synonyms().count()==0 ? "" : term.synonyms().join('\n'));
			qi_term.exec();

			id2ngsd.insert(term.id(), qi_term.lastInsertId().toInt());
		}
        out << "Imported " << id2ngsd.count() << " non-obsolete HPO terms." << Qt::endl;

		//add DB import info
		QString version = terms.version();
		version.replace("hp/", "").replace("releases/", "");
		db.setDatabaseInfo("HPO", version);

		//insert parent-child relations between (valid) terms
		int c_ins_parent = 0;
		for (int i=0; i<terms.size(); ++i)
		{
			const OntologyTerm& term = terms.get(i);
			if (term.isObsolete()) continue;

			int c_db = id2ngsd.value(term.id(), -1);
			if (c_db==-1) continue;

			foreach(const QByteArray& p_id, term.parentIDs())
			{
				int p_db = id2ngsd.value(p_id, -1);
				if (p_db==-1)
				{
                    out << "Notice: Parent term '" << p_id << "' is not a valid term!" << Qt::endl;
					continue;
				}

				qi_parent.bindValue(0, p_db);
				qi_parent.bindValue(1, c_db);
				qi_parent.exec();

				++c_ins_parent;
			}
		}
        out << "Imported " << c_ins_parent << " parent-child relations between terms from HPO." << Qt::endl;

		//import obsolete terms and link to replacement terms
		int c_ins_obs = 0;
		int c_ins_obs_with_replace = 0;
		for (int i=0; i<terms.size(); ++i)
		{
			const OntologyTerm& term = terms.get(i);
			if (!term.isObsolete()) continue;

			QVariant replace_id_db;
			QByteArray replace_id = term.replacedById();
			if (!replace_id.isEmpty())
			{
				int ngsd_id = id2ngsd.value(replace_id, -1);
				if (ngsd_id==-1)
				{
                    out << "Notice: Replacement term '" << replace_id << "' is not a valid term!" << Qt::endl;
					continue;
				}
				else
				{
					replace_id_db = ngsd_id;
				}
			}

			qi_obs.bindValue(0, term.id());
			qi_obs.bindValue(1, term.name());
			qi_obs.bindValue(2, term.definition());
			qi_obs.bindValue(3, replace_id_db);
			qi_obs.exec();

			++c_ins_obs;
			if (!replace_id_db.isNull()) ++c_ins_obs_with_replace;
		}
        out << "Imported " << c_ins_obs << " obsolete HPO terms (" << c_ins_obs_with_replace << " with replacement)." << Qt::endl;

		return id2ngsd;
	}

	void parseHpoPhen(QHash<QByteArray, int> id2ngsd, QHash<int, AnnotatedList>& term2diseases)
	{
		if (getInfile("hpophen") == "") return;

		int lineCount = 0;
		int added = 0;
		bool debug = getFlag("debug");

		QTextStream out(stdout);
		if (debug) out << "Starting analysis of hpophen file\n";

		// parse phenotype.hpoa file for evidence information
		QSharedPointer<QFile> fp = Helper::openFileForReading(getInfile("hpophen"));

		while(! fp->atEnd())
		{
			lineCount++;
			QByteArray line = fp->readLine();

			if (line.startsWith('#')) continue;

			QByteArrayList parts = line.split('\t');

			if (parts[2].length() > 0) continue; // Qualifier Not: term NOT associated to the disease

			QByteArray term = parts[3].trimmed();
			QByteArray disease = parts[4].trimmed();
			QByteArray evidence = parts[5].trimmed();

			int term_id = id2ngsd.value(term, -1);
			if (term_id == -1)
			{
				if (debug) out << "Term not found in id2ngsd: " << term << "\n";
				continue;
			}


			ExactSources e_src = ExactSources();
			e_src.term2disease = QString("hpoPhen line ") + QString::number(lineCount);
			term2diseases[term_id].add(disease, "HPO", evidence,  translateHpoEvidence(evidence), e_src);
			added++;

			if (debug) out << "Imported term2disease relation:\t" << term << "-" << disease << ":\t" << evidence << "\t fin_evi:\t" << Phenotype::evidenceToString(translateHpoEvidence(evidence)) << "\n";
		}

		out << "Imported " << added << " term-disease relations from HPO (hpophen).\n";
		fp->close();
	}

	void parseG2P(NGSD& db, const QHash<QByteArray, int>& id2ngsd, QHash<QByteArray, AnnotatedList>& disease2genes, QHash<int, AnnotatedList>& term2diseases, QHash<int, AnnotatedList>& term2genes)
	{
		QString filename = getInfile("g2p");
		if (filename=="") return;

		bool debug = getFlag("debug");
		QTextStream out(stdout);
		if (debug) out << "Parsing G2P..." << Qt::endl;
		int countT2D = 0;
		int countD2G = 0;
		int countT2G = 0;

		VersatileFile file(filename);
		file.open(QFile::ReadOnly|QFile::Text);

		//read header
		QByteArray line = file.readLine(true);
		int header_parts = line.split(',').count();
		if (header_parts!=24) THROW(FileParseException, "G2P file header contains " + QString::number(header_parts) + " columns, but 24 expected!");

		QList<QByteArray> non_hgc_genes;
		QSet<QByteArray> bad_hpo_terms;
		QByteArray source = "G2P";
		int line_nr = 0;
        QRegularExpression mim_exp("([0-9]{6})");
		while(!file.atEnd())
		{
			line_nr++;
			line = file.readLine(true);
			QByteArrayList parts = line.split(',');
			parts = reconstructStrings(parts); // merge escaped strings that contained commas
			if (parts.count()!=24) THROW(FileParseException, "G2P file contains " + QString::number(parts.count()) + " columns, but 24 expected!");

			QByteArray gene = parts[1].trimmed();
			QByteArray disease_num = parts[6].trimmed();
			QByteArray disease = "OMIM:" + parts[6].trimmed();
			QByteArray g2p_evi = parts[10].trimmed();
			//ntradictory or refuted entries must not result in positive HPO-gene relations
			if (g2p_evi == "disputed" || g2p_evi == "refuted") continue;
			PhenotypeEvidenceLevel evidence = translateD2GEvidence(g2p_evi);
			QByteArrayList hpo_terms = parts[17].trimmed().split(';');

			//verify information
			int gene_db_id = db.geneId(gene);
			if (gene_db_id == -1)
			{
				non_hgc_genes.append(gene);
				// add term2disease relations
				foreach (QByteArray term, hpo_terms)
				{
					term = term.trimmed();

					int term_db_id = id2ngsd.value(term, -1);
                    if (term_db_id != -1 && mim_exp.match(disease_num).hasMatch())
					{
						ExactSources e_src = ExactSources();
						e_src.term2disease = QString("G2P line") + QString::number(line_nr);
						term2diseases[term_db_id].add(disease, source, g2p_evi,  evidence, e_src);
						countT2D++;
						if (debug) out << "G2P\tTERM2DISEASE\tTERM,DISEASE,GENE\t" << term << "\t" << disease << "\t''\t" << "\tSource:\t" << e_src.term2disease <<"\n";
					}
					else
					{
						bad_hpo_terms.insert(term);
					}
				}
			}
			else
			{
				QByteArray approved_gene_symbol = db.geneSymbol(gene_db_id);

				foreach (QByteArray term, hpo_terms)
				{
					term = term.trimmed();

					int term_db_id = id2ngsd.value(term, -1);
					if (term_db_id != -1)
					{
						ExactSources e_src = ExactSources();
						e_src.term2gene = QString("G2P line") + QString::number(line_nr);
						term2genes[term_db_id].add(approved_gene_symbol, source, g2p_evi, evidence, e_src);
						countT2G++;
						if (debug) out << "G2P\tTERM2GENE\tTERM,DISEASE,GENE\t" << term << "\t''\t" << gene << "\tSource:\t" << e_src.term2gene << "\tapproved_gene_symbol:\t" << approved_gene_symbol << "\n";

                        if (mim_exp.match(disease_num).hasMatch())
						{
							e_src = ExactSources();
							e_src.term2disease = QString("G2P line") + QString::number(line_nr);
							term2diseases[term_db_id].add(disease, source, g2p_evi, evidence, e_src);
							countT2D++;
							if (debug) out << "G2P\tTERM2DISEASE\tTERM,DISEASE,GENE\t" << term << "\t" << disease << "\t''\t" << "\tSource:\t" << e_src.term2disease <<"\n";
						}

					}
					else
					{
						bad_hpo_terms.insert(term);
					}
				}
                if (mim_exp.match(disease_num).hasMatch())
				{
					ExactSources e_src = ExactSources();
					e_src.term2disease = QString("G2P line") + QString::number(line_nr);
					disease2genes[disease].add(approved_gene_symbol, source, g2p_evi, evidence, e_src);
					countD2G++;
					if (debug) out << "G2P\tTERM2GENE\tTERM,DISEASE,GENE\t" << "''\t" << disease << "\t" << gene << "\tSource:\t" << e_src.term2gene << "\tapproved_gene_symbol:\t" << approved_gene_symbol << "\n";
				}
			}
		}

		out << "Imported " << countD2G << " disease-gene relations, " << countT2D << " term-disease relations, " << countT2G << " term-gene relations from G2P.\n";
	}

	void parseGenCC(NGSD& db, QHash<QByteArray, AnnotatedList>& disease2genes)
	{
		if (getInfile("gencc") == "") return;

		//parse gencc_submission.tsv - some entries contain newlines => we need to restore actual lines...
		QByteArrayList lines;
		VersatileFile file(getInfile("gencc"));
		file.open(QFile::ReadOnly|QIODevice::Text);
		file.readLine(); //remove header
		while(!file.atEnd())
		{
			QByteArray line = file.readLine(true);
			if (line.startsWith("SGC-"))
			{
				lines << line;
			}
			else
			{
				lines[lines.count()-1] += " "+line;
			}
		}

		QTextStream out(stdout);
		QByteArray source = "GenCC";
		int c_imported = 0;
		int c_not_omim = 0;
		int c_invalid_hgnc = 0;
		int c_no_evidence = 0;
		int c_wrong_number_of_parts = 0;
		for(QByteArray line: std::as_const(lines))
		{
			//split and check
			QByteArrayList parts = line.split('\t');

			if (parts.count()!=31)
			{
				//try and remove tabs within double quotes...
				bool in_quotes = false;
				for (int i = 0; i < line.size(); )
				{
					if (line[i] == '"')
					{
						in_quotes = !in_quotes;
						++i;
					}
					else if (in_quotes && line[i] == '\t')
					{
						line.remove(i, 1); // remove tab inside quotes
					}
					else
					{
						++i;
					}
				}
				parts = line.split('\t');

				//if not fixable > skip line
				if (parts.count()!=31)
				{
					++c_wrong_number_of_parts;
					continue;
				}
			}

			//only OMIM entries
			QByteArray disease = parts[6].trimmed();
			if (!disease.startsWith("OMIM:"))
			{
				++c_not_omim;
				continue;
			}

			//parse evidence level
			QByteArray gencc_evi = parts[9].trimmed();
			// NGSD has no negative evidence level; exclude negative GenCC assertions.
			if (gencc_evi == "Disputed" || gencc_evi == "Disputed Evidence" || gencc_evi == "Refuted" || gencc_evi == "Refuted Evidence") continue;

			PhenotypeEvidenceLevel evidence = translateGenccEvidence(gencc_evi, line);
			if (evidence == PhenotypeEvidenceLevel::NA)
			{
				++c_no_evidence;
				continue;
			}
			
			//parse gene
			int gene_db_id = db.hgncIdToGeneId(parts[2].trimmed());
			if (gene_db_id == -1)
			{
				++c_invalid_hgnc;
				continue;
			}

			ExactSources e_src = ExactSources();
			e_src.disease2gene = QString("GenCC entry ") + parts[0];
			disease2genes[disease].add(db.geneSymbol(gene_db_id), source, gencc_evi, evidence, e_src);
			c_imported++;
		}

        out << "Imported " << c_imported << " disease-gene relations from GenCC" << Qt::endl;
        out << "  Skipped " << c_not_omim << " lines without OMIM term." << Qt::endl;
		out << "  Skipped " << c_no_evidence << " lines without evidence." << Qt::endl;
		out << "  Skipped " << c_invalid_hgnc << " lines without valid HGNC ID." << Qt::endl;
		out << "  Skipped " << c_wrong_number_of_parts << " lines without invalid part count." << Qt::endl;
	}

	QByteArrayList reconstructStrings(const QByteArrayList& parts, int expected_size=-1)
	{
		// if parts size bigger than expected, try to reconstruct strings that were split:
		if (parts.length() > expected_size)
		{
			QByteArrayList cleaned_parts = QByteArrayList();

			for (int i=0; i<parts.length(); i++)
			{
				if (parts[i].startsWith('"') && !parts[i].endsWith('"')) // starts with " but doesn't end with "
				{
					QByteArray combined_part = parts[i];
					do
					{
						i++;
						if (i<parts.count())
						{
							combined_part.append(parts[i]);
						}

					}
					while (i<parts.count() && !parts[i].endsWith('"'));

					cleaned_parts.append(combined_part);
				}
				else
				{
					cleaned_parts.append(parts[i]);
				}

			}
			return cleaned_parts;
		}

		return parts;
	}

	/// turns a given HPO Evidence value into one from the Evidences enum
	static PhenotypeEvidenceLevel translateHpoEvidence(const QString& hpo_evi)
	{
		//IEA (inferred from electronic annotation): Annotations extracted by parsing the Clinical Features sections of the Online Mendelian Inheritance in Man resource are assigned the evidence code “IEA”.
		//PCS (published clinical study) is used for used for information extracted from articles in the medical literature. Generally, annotations of this type will include the pubmed id of the published study in the DB_Reference field.
		//TAS (traceable author statement) is used for information gleaned from knowledge bases such as OMIM or Orphanet that have derived the information from a published source..
		if (hpo_evi == "IEA")
		{
			return PhenotypeEvidenceLevel::LOW;
		}
		else if (hpo_evi == "TAS")
		{
			return PhenotypeEvidenceLevel::MEDIUM;
		}
		else if (hpo_evi == "PCS")
		{
			return PhenotypeEvidenceLevel::HIGH;
		}
		else
		{
			THROW(ArgumentException, "Given Evidence is not a HPO evidence value: " + QString(hpo_evi));
		}
	}

	/// turns a given G2P Evidence value into one from the Evidences enum
	static PhenotypeEvidenceLevel translateD2GEvidence(const QByteArray& g2p_evi)
	{
		//disease confidence: https://www.ebi.ac.uk/gene2phenotype/about/terminology
		if (g2p_evi=="definitive" || g2p_evi=="strong")
		{
			return PhenotypeEvidenceLevel::HIGH;
		}
		else if (g2p_evi=="moderate")
		{
			return PhenotypeEvidenceLevel::MEDIUM;
		}
		else if (g2p_evi=="limited" || g2p_evi=="disputed" || g2p_evi=="refuted")
		{
			return PhenotypeEvidenceLevel::LOW;
		}
		else
		{
			THROW(ArgumentException, "Unsupported G2P evidence value '" + g2p_evi + "'");
		}
	}

	/// turns a given GenCC Evidence value into one from the Evidences enum
	static PhenotypeEvidenceLevel translateGenccEvidence(const QByteArray& gencc_evi, const QString& line)
	{
		//Definitive, Strong, Moderate, Supportive, Limited, Disputed, Refuted, Animal, No Known
		if (gencc_evi == "No Known")
		{
			return PhenotypeEvidenceLevel::NA;
		}
		else if (gencc_evi == "No Known Disease Relationship")
		{
			return PhenotypeEvidenceLevel::NA;
		}
		else if (gencc_evi == "Animal" || gencc_evi == "Animal Model Only")
		{
			return PhenotypeEvidenceLevel::LOW;
		}
		else if (gencc_evi == "Limited")
		{
			return PhenotypeEvidenceLevel::LOW;
		}
		else if (gencc_evi == "Supportive")
		{
			return PhenotypeEvidenceLevel::LOW;
		}
		else if (gencc_evi == "Moderate")
		{
			return PhenotypeEvidenceLevel::MEDIUM;
		}
		else if (gencc_evi == "Strong")
		{
			return PhenotypeEvidenceLevel::HIGH;
		}
		else if (gencc_evi == "Definitive")
		{
			return PhenotypeEvidenceLevel::HIGH;
		}
		else
		{
			THROW(ArgumentException, "Given Evidence is not a GenCC evidence value: " + QString(gencc_evi) + " in line:\n" + line);
		}
	}

	static void debugGene(NGSD& db, QTextStream& out, int line, QByteArray gene, const QHash<int, AnnotatedList>& term2genes, const QHash<int, AnnotatedList>& term2diseases, const QHash<QByteArray, AnnotatedList>& disease2genes)
	{
		if (gene.isEmpty()) return;
		out << "Debug gene " << gene << " - line " << line << Qt::endl;

		//direct term>gene relations
		for (auto it=term2genes.begin(); it!=term2genes.end(); ++it)
		{
			foreach(const AnnotatedItem& item, it.value().items())
			{
				if (item.item==gene)
				{
					const Phenotype& pheno = db.phenotype(it.key());
					out << " - term>gene: " << pheno.accession() << "/" << pheno.name() << ">" << gene << " " << item.exactSources.toString() << Qt::endl;
				}
			}
		}

		//gene>disease relations
		for (auto it=disease2genes.begin(); it!=disease2genes.end(); ++it)
		{
			foreach(const AnnotatedItem& item, it.value().items())
			{
				if (item.item==gene)
				{
					QByteArray disease = it.key();
					out << " - gene>disease: " << gene << ">" << disease << " " << item.exactSources.toString() << Qt::endl;

					for(auto it2=term2diseases.begin(); it2!=term2diseases.end(); ++it2)
					{
						foreach(const AnnotatedItem& item2, it2.value().items())
						{
							if (item2.item==disease)
							{

								const Phenotype& pheno = db.phenotype(it2.key());
								out << "   - disease>term: " << disease << ">" << pheno.accession() << "/" << pheno.name() << Qt::endl;
							}
						}
					}
				}
			}
		}
	}

	virtual void main()
	{
		//init
		NGSD db(getFlag("test"));
		QTextStream out(stdout);
		bool debug = getFlag("debug");
		QByteArray debug_gene = getString("debug_gene").toUtf8();

		//check parameters
		QString omim_file = getInfile("omim");
		QString omim_gene_file = getInfile("omim_genes");
		if ((omim_file!="" && omim_gene_file=="") || (omim_file=="" && omim_gene_file!="")) THROW(CommandLineParsingException, "Both 'omim' and 'omim_genes' parameters are needed to import OMIM gene-disease relations!");

		//check tables exist
		db.tableExists("hpo_term");
		db.tableExists("hpo_parent");
		db.tableExists("hpo_genes");
		db.tableExists("hpo_obsolete");

		//check if gene table exists and contains HGNC genes:
		db.tableExists("gene");
		SqlQuery test_gene_table = db.getQuery();
		test_gene_table.exec("SELECT count(*) FROM gene;");
		while (test_gene_table.next())
		{
			if (test_gene_table.value(0) == 0)
			{
				THROW(DatabaseException, "Table 'gene' is empty. Please import HGNC database before importing HPO.")
			}
		}

		//clear tables if not empty
		if (!db.tableEmpty("hpo_term") || !db.tableEmpty("hpo_parent") || !db.tableEmpty("hpo_genes"))
		{
			if (getFlag("force"))
			{
				db.clearTable("hpo_obsolete");
				db.clearTable("hpo_genes");
				db.clearTable("hpo_parent");
				db.clearTable("hpo_term");
			}
			else
			{
				THROW(DatabaseException, "Tables already contain data! Use '-force' to overwrite old data!");
			}
		}

		// import HPO Ontology to DB
		QHash<QByteArray, int> id2ngsd = importHpoOntology(db);

		QHash<int, AnnotatedList> term2genes;
		QHash<int, AnnotatedList > term2diseases;
		QHash<QByteArray, AnnotatedList> disease2genes;

		// parse Evidence files if provided
		// parse DDG2P file
		parseG2P(db, id2ngsd, disease2genes, term2diseases, term2genes);
		debugGene(db, out, __LINE__, debug_gene, term2genes, term2diseases, disease2genes);

		// parse gencc-submissions.csv file
		parseGenCC(db, disease2genes);
		debugGene(db, out, __LINE__, debug_gene, term2genes, term2diseases, disease2genes);

		// parse phenotype.hpoa file
		parseHpoPhen(id2ngsd, term2diseases);
		debugGene(db, out, __LINE__, debug_gene, term2genes, term2diseases, disease2genes);

		//parse term-disease and disease-gene relations from HPO
		{
			QSharedPointer<QFile> fp = Helper::openFileForReading(getInfile("anno"));
			QSet<QByteArray> non_hgnc_genes;
			PhenotypeList inheritance_terms = db.phenotypeChildTerms(db.phenotypeIdByAccession("HP:0000005"), true); //Mode of inheritance
			int lineCount = 0;
			int added_t2g = 0;
			int added_t2d = 0;
			int added_d2g = 0;
			QString exactSource;
			while(!fp->atEnd())
			{
				lineCount++;
				exactSource = QString("HPO line ") + QString::number(lineCount);

				QByteArrayList parts = fp->readLine().split('\t');
				if (parts.count()<5) continue;
				if (parts.count()>5) THROW(FileParseException, "Found line with more than 5 tab-separated parts in " + getInfile("anno") + ". The file might by outdated!");
				
				//skip header line
				if (parts[0]=="hpo_id") continue;

				// parse line
				QByteArray disease = parts[4].trimmed();
				QByteArray gene = parts[3].trimmed();
				QByteArray term_accession = parts[0].trimmed();

				int gene_db_id = db.geneId(gene);
				int term_db_id = id2ngsd.value(term_accession, -1);

				if (term_db_id!=-1)
				{
					if (inheritance_terms.containsAccession(term_accession))
					{
						if (gene_db_id!=-1)
						{
							if (debug) out << "HPO-GENE: " << term_accession << " - " << gene << "\n";

							ExactSources e_src = ExactSources();
							e_src.term2gene = exactSource;
							term2genes[term_db_id].add(db.geneSymbol(gene_db_id), "HPO", "", PhenotypeEvidenceLevel::NA, e_src);
							++added_t2g;
						}
					}
					else
					{
						if (debug) out << "HPO-DISEASE: " << term_accession << " - " << disease << "\n";

						ExactSources e_src = ExactSources();
						e_src.term2disease = exactSource;
						term2diseases[term_db_id].add(disease, "HPO", "", PhenotypeEvidenceLevel::NA, e_src);
						++added_t2d;
					}
				}

				if (gene_db_id!=-1)
				{
					if (debug) out << "DISEASE-GENE (HPO): " << disease << " - " << db.geneSymbol(gene_db_id) << "\n";

					ExactSources e_src = ExactSources();
					e_src.disease2gene = exactSource;
					disease2genes[disease].add(db.geneSymbol(gene_db_id), "HPO", "", PhenotypeEvidenceLevel::NA, e_src);
					++added_d2g;
				}
				else
				{
					non_hgnc_genes << gene;
				}
			}
			fp->close();

			out << "Imported " << added_d2g << " disease-gene relations, " << added_t2d << " term-disease relations, " << added_t2g << " term-gene relations from HPO (anno).\n";
			foreach(const QByteArray& gene, non_hgnc_genes)
			{
                out << "Skipped gene '" << gene << "' because it is not an approved HGNC symbol!" << Qt::endl;
			}
		}
		debugGene(db, out, __LINE__, debug_gene, term2genes, term2diseases, disease2genes);

		//parse disease-gene relations from OMIM
		if (omim_file!="")
		{
			if (debug) out << "Parsing OMIM gene file..." << Qt::endl;
			QMap<QByteArray, QByteArray> mim2gene;
			VersatileFile file(omim_gene_file, false);
			file.open(QFile::ReadOnly|QIODevice::Text);
			while(!file.atEnd())
			{
				QByteArray line = file.readLine(true);
				if (line.isEmpty() || line[0]=='#') continue;

				QByteArrayList parts = line.split('\t'); //mim, type, NCBI ID, HGNC symbol, Ensembl ID
				if (parts.count()<4) continue;

				//check type
				QByteArray type = parts[1].trimmed();
				if (!type.contains("gene")) continue; //there are entries with type 'gene/phenotype'

				//check gene
				QByteArray gene = parts[3].trimmed();
				if (gene.isEmpty()) continue;

				//check MIM
				QByteArray mim = parts[0].trimmed();
				if (mim.isEmpty()) continue;

				//convert gene to approved symbol
				QByteArray gene_approved = db.geneToApproved(gene);
				if (gene_approved.isEmpty()) continue;

				mim2gene[mim] = gene_approved;
			}

			int lineCount = 0;
			int count = 0;
			int skipped_not_mapping3 = 0;
			int skipped_not_phenotype = 0;
			int skipped_gene_mim_invalid = 0;
			int skipped_disease_mim_invalid = 0;
			if (debug) out << "Parsing OMIM disease file..." << Qt::endl;
			//parse disease-gene relations
            QRegularExpression mim_exp("([0-9]{6})");
            QRegularExpression evi_exp("(\\([1-4]{1}\\))");
			VersatileFile file2(omim_file, false);
			file2.open(QFile::ReadOnly|QIODevice::Text);
			while(!file2.atEnd())
			{
				lineCount++;
				QByteArrayList parts = file2.readLine(true).split('\t');
				if (parts.count()<4) continue;

				QByteArray pheno = parts[0].trimmed();

				//only phenotype mapping key 3
				if (!pheno.contains("(3)"))
				{
					++skipped_not_mapping3;
					continue;
				}

				//no non-disease phentypes e.g. blood type
				if (pheno[0]=='[' || pheno.startsWith("?["))
				{
					++skipped_not_phenotype;
					continue;
				}

				//check gene mim is valid
				QByteArray gene_mim = parts[2].trimmed();
				QByteArray gene = mim2gene.value(gene_mim, "");
				if (gene.isEmpty())
				{
					++skipped_gene_mim_invalid;
					continue;
				}

				//get disease MIM
                QRegularExpressionMatch mim_exp_match = mim_exp.match(pheno);
				if (!mim_exp_match.hasMatch())
				{
					++skipped_disease_mim_invalid;
					continue;
				}
				QByteArray disease_mim = mim_exp_match.captured(1).toUtf8(); // mim number for phenotype

				//make sure the gene symbol is approved by HGNC
				int approved_id = db.geneId(gene);
				if (approved_id==-1)
				{
					if (debug) out << "Skipped gene '" << gene << "' because it is not an approved HGNC symbol!\n";
					continue;
				}
				QByteArray gene_approved = db.geneSymbol(approved_id);

				if (debug) out << "DISEASE-GENE (OMIM): OMIM:" << disease_mim << " - " << gene_approved << "\n";

				ExactSources e_src = ExactSources();
				e_src.disease2gene = QString("OMIM line ") + QString::number(lineCount);
				disease2genes["OMIM:"+disease_mim].add(db.geneSymbol(approved_id), "OMIM", "3", PhenotypeEvidenceLevel::HIGH, e_src);
				count++;
			}
			out << "Imported " << count << " disease-gene relations from OMIM.\n";
			if (skipped_not_mapping3>0) out << "  - skipped " << skipped_not_mapping3 << " diseases because not mapping key (3).\n";
			if (skipped_not_phenotype>0) out << "  - skipped " << skipped_not_phenotype << " diseases because not phenotype.\n";
			if (skipped_gene_mim_invalid>0) out << "  - skipped " << skipped_gene_mim_invalid << " diseases because gene MIM not valid.\n";
			if (skipped_disease_mim_invalid>0) out << "  - skipped " << skipped_disease_mim_invalid << " diseases because disease MIM could not be determined.\n";
		}
		debugGene(db, out, __LINE__, debug_gene, term2genes, term2diseases, disease2genes);

		//parse disease-gene relations from ClinVar
		QString clinvar_file = getInfile("clinvar");
		if (clinvar_file!="")
		{
            if (debug) out << "Prasing ClinVar..." << Qt::endl;
			int added_t2g = 0;
			int added_d2g = 0;

			//check file is not zipped
			if (clinvar_file.endsWith(".vcf.gz")) THROW(CommandLineParsingException, "ClinVar must not be gzipped!");

			//parse disease-gene relations
			QSharedPointer<QFile> fp = Helper::openFileForReading(clinvar_file);
			int lineCount = 0;
			while(!fp->atEnd())
			{
				lineCount++;
				QByteArray line = fp->readLine().trimmed();
				if (!line.contains("CLNSIG=Pathogenic") && !line.contains("CLNSIG=Likely_pathogenic")) continue;

				QByteArrayList parts = line.split('\t');
				if (parts.count()<8) continue;

				//parse gene/disease info from from INFO field
				GeneSet genes;
				QByteArrayList diseases;
				QByteArrayList hpos;
				QByteArrayList info_parts = parts[7].split(';');
				foreach(const QByteArray& part, info_parts)
				{
					if (part.startsWith("GENEINFO="))
					{
						QByteArrayList geneinfo_parts = part.mid(9).split('|');
						foreach(QByteArray geneinfo, geneinfo_parts)
						{
							int colon_idx = geneinfo.indexOf(':');
							if (colon_idx==-1) continue;
							genes << geneinfo.left(colon_idx);
						}
					}
					if (part.startsWith("CLNDISDB=") || part.startsWith("CLNDISDBINCL="))
					{
						QByteArrayList disease_parts = part.mid(part.indexOf('=')+1).replace(',', '|').split('|');
						foreach(QByteArray disease_part, disease_parts)
						{
							if (disease_part.startsWith("OMIM:"))
							{
								diseases << disease_part.trimmed();
							}
							else if (disease_part.startsWith("Orphanet:ORPHA"))
							{
								diseases << disease_part.replace("Orphanet:ORPHA", "ORPHA:").trimmed();
							}
							else if (disease_part.startsWith("Human_Phenotype_Ontology:"))
							{
								hpos << disease_part.replace("Human_Phenotype_Ontology:", "").trimmed();
							}
						}
					}
				}
				if (genes.isEmpty() || (diseases.isEmpty() && hpos.isEmpty())) continue;

				for (const QByteArray& gene : std::as_const(genes))
				{
					//make sure the gene symbol is approved by HGNC
					int approved_id = db.geneId(gene);
					if (approved_id==-1)
					{
                        if (debug) out << "Skipped gene '" << gene << "' because it is not an approved HGNC symbol!" << Qt::endl;
						continue;
					}
					QByteArray gene_approved = db.geneSymbol(approved_id);

					for (const QByteArray& disease : std::as_const(diseases))
					{
						if (debug) out << "DISEASE-GENE (ClinVar): " << disease << " - " << gene_approved << "\n";

						ExactSources e_src = ExactSources();
						e_src.disease2gene = QString("ClinVar line ") + QString::number(lineCount);
						disease2genes[disease].add(gene_approved, "ClinVar", "", PhenotypeEvidenceLevel::NA, e_src);
						++added_d2g;
					}
					foreach(const QByteArray& hpo, hpos)
					{
						if (debug) out << "HPO-GENE (ClinVar): " << hpo << " - " << gene_approved << "\n";
						int term_db_id = id2ngsd.value(hpo, -1);
						if (term_db_id != -1)
						{
							ExactSources e_src = ExactSources();
							e_src.term2gene = QString("ClinVar line ") + QString::number(lineCount);
							term2genes[term_db_id].add(gene_approved, "ClinVar", "", PhenotypeEvidenceLevel::NA, e_src);
							++added_t2g;
						}
					}
				}
			}
			fp->close();

			out << "Imported " << added_d2g << " disease-gene relations, " << added_t2g << " term-gene relations from ClinVar.\n";
		}
		debugGene(db, out, __LINE__, debug_gene, term2genes, term2diseases, disease2genes);

		// parse hpo-gene relations from HGMD (phenbase dbdump file):
		QString hgmd_file = getInfile("hgmd");
		if(hgmd_file != "")
		{
			int added_t2g = 0;
			if (debug) out << "Parsing HGMD phenbase dump file..." << Qt::endl;
			// define look-up tables
			QMultiMap<int, QByteArray> phenid2gene_mapping = QMultiMap<int, QByteArray>();
            QMultiMap<QByteArray,int> cui2phenid_mapping = QMultiMap<QByteArray,int>();
            QMultiMap<QByteArray,QByteArray> hpo2cui_mapping = QMultiMap<QByteArray,QByteArray>();

			VersatileFile file(hgmd_file);
			file.open(QFile::ReadOnly|QFile::Text);
			int line_number = 0;
			while(!file.atEnd())
			{
				line_number++;
				// show progress
                if(debug && line_number%100 == 0) out << "\tparsed " << line_number << " lines..." << Qt::endl;
				QByteArray line = file.readLine().trimmed();
				if (line.isEmpty()) continue;

				// parse concept table
				if(line.startsWith("INSERT INTO `concept` VALUES "))
				{
				   // parse insert line
				   QString value_string = line.mid(31);
				   value_string.chop(3);
				   QStringList tuples = value_string.split("'),('");

				   // parse tuples
				   foreach(const QString& tuple, tuples)
				   {
					   QStringList tuple_entries = tuple.split("','");

					   // check if tuple size is correct
					   if(tuple_entries.size() != 10)
					   {
						   THROW(FileParseException, "Invalid number of columns in INSERT Statement in line " + QString::number(line_number) + "\n" + tuple);
					   }

					   // ignore all non HPO entries:
					   if(tuple_entries.at(2).trimmed() != "HPO") continue;

					   QByteArray cui = tuple_entries.at(0).toUtf8();
					   QByteArray hpo = tuple_entries.at(3).toUtf8();

					   // skip already stored realations (due to old/different description/synonyms)
					   if(hpo2cui_mapping.contains(hpo, cui)) continue;

					   hpo2cui_mapping.insert(hpo, cui);
				   }
				}
				else if(line.startsWith("INSERT INTO `hgmd_mutation` VALUES "))
				{
					// parse insert line
					QString value_string = line.mid(36);
					value_string.chop(2);
					QStringList tuples = value_string.split("),(");

					// parse tuples
					foreach(const QString& tuple, tuples)
					{
						QStringList tuple_entries = tuple.split(",");

						// check if tuple size is correct
						if(tuple_entries.size() != 3)
						{
							THROW(FileParseException, "Invalid number of columns in INSERT Statement in line " + QString::number(line_number) + "\n" + tuple);
						}

						//parse gene name
						QByteArray gene_name = tuple_entries.at(1).toUtf8();
						int phen_id = Helper::toInt(tuple_entries.at(2).toUtf8(), "phen_id", QString::number(line_number));
						//remove quotes
						gene_name.remove(0, 1);
						gene_name.remove((gene_name.size() - 1), 1);

						// skip already stored mappings to save memory
						if(phenid2gene_mapping.contains(phen_id, gene_name)) continue;

						phenid2gene_mapping.insert(phen_id, gene_name);
					}
				}
				else if(line.startsWith("INSERT INTO `phenotype_concept` VALUES "))
				{
					// parse insert line
					QString value_string = line.mid(40);
					value_string.chop(2);
					QStringList tuples = value_string.split("),(");

					// parse tuples
					foreach(const QString& tuple, tuples)
					{
						QStringList tuple_entries = tuple.split(",");

						// check if tuple size is correct
						if(tuple_entries.size() != 3)
						{
							THROW(FileParseException, "Invalid number of columns in INSERT Statement in line " + QString::number(line_number) + "\n" + tuple);
						}

						//parse cui
						QByteArray cui = tuple_entries.at(2).toUtf8();
						int phen_id = Helper::toInt(tuple_entries.at(0).toUtf8(), "phen_id", QString::number(line_number));
						//remove quotes
						cui.remove(0, 1);
						cui.remove((cui.size() - 1), 1);

						// skip already stored mappings to save memory
						if(cui2phenid_mapping.contains(cui, phen_id)) continue;

						cui2phenid_mapping.insert(cui, phen_id);
					}
				}
			}


			// create hpo-gene relation
            if (debug) out << "Creating HPO-gene relation from HGMD file..." << Qt::endl;

			int i = 0;
			foreach (const QByteArray& hpo, hpo2cui_mapping.keys())
			{
				i++;

				// get the corresponding cui for each hpo term:
				foreach(const QByteArray& cui, hpo2cui_mapping.values(hpo))
				{
					// get all phenotype ids for given cui
					if(!cui2phenid_mapping.contains(cui))
					{
                       if (debug) out << "No phenotype id found for CUI '" << cui << "' (HGMD file)!" << Qt::endl;
					   continue;
					}

					foreach(int phen_id, cui2phenid_mapping.values(cui))
					{
						// get all genes for a given phenotype id
						if(!phenid2gene_mapping.contains(phen_id))
						{
                            if (debug) out << "No gene found for phenotype id " << QByteArray::number(phen_id) << " (HGMD file)!" << Qt::endl;
							continue;
						}

						foreach(const QByteArray& gene, phenid2gene_mapping.values(phen_id))
						{
							//make sure the gene symbol is approved by HGNC
							int approved_id = db.geneId(gene);
							if (approved_id==-1)
							{
                                if (debug) out << "Skipped gene '" << gene << "' because it is not an approved HGNC symbol (HGMD file)!" << Qt::endl;
								continue;
							}
							QByteArray gene_approved = db.geneSymbol(approved_id);

							// add gene to hpo list:
							if (debug || debug_gene==gene_approved) out << "HPO-GENE (HGMD): " << hpo << " - " << gene_approved << " (cui=" << cui << " phenid=" << phen_id << ")" << Qt::endl;
							int term_db_id = id2ngsd.value(hpo, -1);
							if (term_db_id != -1)
							{
								ExactSources e_src = ExactSources();
								e_src.term2gene = QString("HGMD unknown line");
								term2genes[term_db_id].add(gene_approved, "HGMD", "", PhenotypeEvidenceLevel::NA, e_src); // is there some evidence in the file that could be parsed?
								++added_t2g;
							}
						}
					}
				}

				// show progress
				if(debug && (i%1000 == 0))
				{
					out << "\t" << i << " of " << hpo2cui_mapping.keys().size() << "hpo terms parsed \n";
				}
			}

			out << "Imported " << added_t2g << " term-gene relations from HGMD.\n";
		}
		debugGene(db, out, __LINE__, debug_gene, term2genes, term2diseases, disease2genes);

		// import gathered data:
        out << "Gathering all term2gene relations" << Qt::endl;

		foreach (int term_id, term2diseases.keys())
		{
			foreach (const AnnotatedItem& disease, term2diseases[term_id].items())
			{
				foreach (const AnnotatedItem& gene, disease2genes[disease.item].items())
				{
					// if one of the evidencess is NA take the other one. If both have a value take the lower ranked one.
					PhenotypeEvidenceLevel evi;
					if (disease.evi == PhenotypeEvidenceLevel::NA)
					{
						evi = gene.evi;
					}
					else if (gene.evi == PhenotypeEvidenceLevel::NA)
					{
						evi = disease.evi;
					}
					else
					{
						evi = (int) disease.evi < (int) gene.evi ? disease.evi : gene.evi;
					}

					SourceDetails src = SourceDetails(); // list all the combined sources?
					src.unite(disease.src);
					src.unite(gene.src);
					ExactSources exactSource = disease.exactSources;
					exactSource.combine(gene.exactSources);

					term2genes[term_id].add(gene.item, src, evi, exactSource);
				}
			}
		}
		debugGene(db, out, __LINE__, debug_gene, term2genes, term2diseases, disease2genes);

        out << "Starting import into NGSD" << Qt::endl;
		// build insert statements with 10000 tuples each (big insertions are way faster than single element insert statements)
		QStringList tuples;
		foreach (int term_id, term2genes.keys())
		{
			foreach (const AnnotatedItem& gene, term2genes[term_id].items())
			{
				if (getFlag("debug"))
				{
					out << "Gene:\t" << gene.item << "\tHPO term id:\t" << term_id << "\t" << "final evidence:\t" << Phenotype::evidenceToString(gene.evi) << "  \torigin:\t" << gene.exactSources.toString() << "\n";
				}
				tuples << QString("(%1, '%2', '%3', '%4')").arg(QString::number(term_id), QString(gene.item), gene.src.toCsvString(), Phenotype::evidenceToString(gene.evi));
			}
		}
		//import
		for (int i=0; i<tuples.count(); i+=10000)
		{
			db.getQuery().exec("INSERT INTO hpo_genes (hpo_term_id, gene, details, evidence) VALUES " + tuples.mid(i, 10000).join(", ") +";");
		}
        out << "Overall imported term-gene relations: " << db.getValue("SELECT COUNT(*) FROM hpo_genes").toInt() << Qt::endl;

		out << "Optimizing term-gene relations (removing genes which are present in all leaf nodes from the parent node)...\n";

		Phenotype root = Phenotype("HP:0000001", "All");
		int removed_genes = 0;
		optimizeHpoGeneTable(root, db, id2ngsd, removed_genes);

		// compute import stats

		// get first level of subtrees:
		PhenotypeList subtree_roots = db.phenotypeChildTerms(db.phenotypeIdByAccession(root.accession()), false);
		QList<PhenotypeList> subtrees;
		for (const Phenotype& pt : std::as_const(subtree_roots))
		{
			subtrees.append(db.phenotypeChildTerms(db.phenotypeIdByAccession(pt.accession()), true));
		}
		QVector<int> subtree_counts(subtree_roots.count());

		//calulate stats:
		QStringList hpo_terms = db.getValues("SELECT ht.hpo_id, hg.gene FROM hpo_genes hg INNER JOIN hpo_term ht ON hg.hpo_term_id = ht.id");
		for (const QString& hpo_term : std::as_const(hpo_terms))
		{
			QByteArray pt = hpo_term.toUtf8();
			for (int i = 0; i < subtree_roots.count(); ++i)
			{
				if (subtrees[i].containsAccession(pt)) subtree_counts[i]++;
			}
		}

		out << "Imported HPO-Gene relations: \n";
		out << " Overall:\t" << hpo_terms.size() << "\n";
		for (int i = 0; i < subtree_roots.count(); ++i)
		{
			out << " " << subtree_roots[i].name() << ":\t" << subtree_counts.at(i) << "\n";
		}

        out << removed_genes << " duplicate genes removed during optimization" << Qt::endl;
	}

	void optimizeHpoGeneTable(const Phenotype& root, NGSD& db, const QHash<QByteArray, int>& pt2id, int& removed_genes)
	{
		// get all child nodes
		int root_id = db.phenotypeIdByAccession(root.accession());
		PhenotypeList children = db.phenotypeChildTerms(root_id, false);

		// abort if leaf node
		if (children.count() == 0) return;

		// get all genes which are associated with the sub-trees
		GeneSet genes_children;
		for (const Phenotype& child : std::as_const(children))
		{
			genes_children.insert(db.phenotypeToGenes(db.phenotypeIdByAccession(child.accession()), true, false));
		}

		// intersect with genes present in the root node
		GeneSet genes_to_remove = genes_children.intersect(db.phenotypeToGenes(root_id, false, false));

		if (genes_to_remove.count() != 0)
		{
			// get phenotype id
			int pt_id = pt2id.value(root.accession());

			// remove all duplicate genes from parent node
			SqlQuery remove_gene_query = db.getQuery();
			remove_gene_query.prepare("DELETE FROM hpo_genes WHERE hpo_term_id=" + QByteArray::number(pt_id) + " AND gene=:0");
			for (const QByteArray& gene :  std::as_const(genes_to_remove))
			{
				remove_gene_query.bindValue(0, gene);
				remove_gene_query.exec();
				removed_genes++;
			}
		}

		// start optimization for all child nodes
		for (const Phenotype& child :  std::as_const(children))
		{
			optimizeHpoGeneTable(child, db, pt2id, removed_genes);
		}

		return;
	}
};

#include "main.moc"

int main(int argc, char *argv[])
{
	ConcreteTool tool(argc, argv);
	return tool.execute();
}
