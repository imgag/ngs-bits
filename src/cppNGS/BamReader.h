#ifndef BAMREADER_H
#define BAMREADER_H

#include "cppNGS_global.h"
#include "Chromosome.h"
#include "Pileup.h"
#include "VariantList.h"
#include "FastaFileIndex.h"
#include "QBitArray"
#include "QHash"
#include "htslib/sam.h"

//Fast wrapper for htslib cigar data to make use more convenient. Note that the wrapper can only be used as long as the underlying BamAlignment exists.
class CPPNGSSHARED_EXPORT CigarData
{
public:
	CigarData(const uint32_t* cigar, uint32_t size)
		: cigar_(cigar)
		, size_(size)
	{
	}

	//returns the number of operations
	uint32_t size() const { return size_; }
	//returns the i'th operation type
	uint32_t opType(uint32_t i) const { return bam_cigar_op(cigar_[i]); }
	//returns the i'th operation type as character
	char opTypeAsChar(uint32_t i) const { return BAM_CIGAR_STR[bam_cigar_op(cigar_[i])]; }
	//returns the i'th operation length
	uint32_t opLength(uint32_t i) const { return bam_cigar_oplen(cigar_[i]); }

private:
	CigarData() = delete;
	const uint32_t* cigar_;
	uint32_t size_;
};

//CigarOp (used for setting CIGAR string only)
struct CigarOp
{
	int Type;
	int Length;

	//Converts the CIGAR type to a char
	char typeAsChar() const
	{
		return BAM_CIGAR_STR[Type];
	}
};

//Representation of a BAM alignment
class CPPNGSSHARED_EXPORT BamAlignment
{
	public:
		//Default constructor
		BamAlignment();
		//Destructor
		~BamAlignment();
		//Copy constructor (makes a deep copy of the alignment > slow)
		BamAlignment(const BamAlignment& rhs);
		//Assignment operator
		BamAlignment& operator=(const BamAlignment& rhs);

		//Returns the read name
		QByteArray name() const
		{
			return QByteArray::fromStdString(bam_get_qname(aln_));
		}

		int chromosomeID() const
		{
			return aln_->core.tid;
		}

		//Returns the start position of the alignment (1-based).
		int start() const
		{
			return aln_->core.pos + 1;
		}
		//Sets the start position of the alignment (1-based).
		void setStart(int start)
		{
			aln_->core.pos = start - 1;
		}

		//Returns the end position of the alignment (1-based).
		int end() const
		{
			return bam_endpos(aln_);
		}

		//Returns the read length.
		//Note: For CRAM files, if bases and qualities are skipped, the length is determined from the CIGAR string. However if the read is unmapped, there is no CIGAR string. In this case -1 is returned.
		int length() const
		{
			if (!length_initialized_)
			{
				if (!containsBases() && !containsQualities())
				{
					length_ = aln_->core.n_cigar ? bam_cigar2qlen(aln_->core.n_cigar, bam_get_cigar(aln_)) : -1;
				}
				else
				{
					length_ = aln_->core.l_qseq;
				}

				length_initialized_ = true;
			}

			return length_;
		}

		//Returns the insert size of the read pair.
		int insertSize() const
		{
			return aln_->core.isize;
		}
		//Sets the insert size
		void setInsertSize(int insert_size)
		{
			aln_->core.isize = insert_size;
		}

		//Returns the mapping quality of the read
		int mappingQuality() const
		{
			return aln_->core.qual;
		}
		//Sets the mapping quality of the read
		void setMappingQuality(int mapping_quality)
		{
			aln_->core.qual = mapping_quality;
		}

		//Returns if the read is paired in sequencing, no matter if it is mapped in a pair.
		bool isPaired() const
		{
			return aln_->core.flag & BAM_FPAIRED;
		}

		//Returns if the read is properly paired in mapping (same chromosome and within the normal insert size distribution).
		bool isProperPair() const
		{
			return aln_->core.flag & BAM_FPROPER_PAIR;
		}

		//Returns if the read is a secondary alignment, i.e. it is usually ignored.
		bool isSecondaryAlignment() const
		{
			return aln_->core.flag & BAM_FSECONDARY;
		}
		//Sets if the read is a secondary alignment.
		void setIsSecondaryAlignment(bool state)
		{
			if (isSecondaryAlignment()!=state)
			{
				aln_->core.flag ^= BAM_FSECONDARY;
			}
		}

		//Returns if the read is a supplementary alignment, i.e. the read is a supplementary part of the an alignment that could only be perfored when splitting the read in several separate pieces.
		bool isSupplementaryAlignment() const
		{
			return aln_->core.flag & BAM_FSUPPLEMENTARY;
		}

		//Returns if the read is unmapped, i.e. it is usually ignored.
		bool isUnmapped() const
		{
			return aln_->core.flag & BAM_FUNMAP;
		}
		//Sets if the read is unmapped.
		void setIsUnmapped(bool state)
		{
			if (isUnmapped()!=state)
			{
				aln_->core.flag ^= BAM_FUNMAP;
			}
		}

		//Returns if the read is a PCR or optical duplicate.
		bool isDuplicate() const
		{
			return aln_->core.flag & BAM_FDUP;
		}

		//Returns if the read is Read 1 (of a read pair)
		bool isRead1() const
		{
			return aln_->core.flag & BAM_FREAD1;
		}
		//Returns if the read is Read 2 (of a read pair)
		bool isRead2() const
		{
			return aln_->core.flag & BAM_FREAD2;
		}

		//Returns if the read is mapped to the reverse strand
		bool isReverseStrand() const
		{
			return aln_->core.flag & BAM_FREVERSE;
		}

		//Returns the CIGAR data wrapper.
		CigarData cigarData() const { return CigarData{bam_get_cigar(aln_), aln_->core.n_cigar}; }

		//Sets the CIGAR data.
		void setCigarData(const QList<CigarOp>& cigar);
		//Returns the CIGAR data as a string.
		QByteArray cigarDataAsString(bool expand=false) const;
		//Returns if the CIGAR is only insertion (or soft-clipped).
		bool cigarIsOnlyInsertion() const;

		//Returns the sequence bases.
		Sequence bases() const;
		//Sets the sequence bases.
		void setBases(const Sequence& bases);
		//Returns the n-th base.
		char base(int n) const
		{
			if (!containsBases()) THROW(ProgrammingException, "BamAlignment does not contain bases, but base(int) used!");
			return seq_nt16_str[bam_seqi(bam_get_seq(aln_), n)];
		}
		//Fills the given vector with integer representations of bases (faster than characters - A=1, C=2, G=4, T=8, N=15)
		QVector<int> baseIntegers() const;
		//Returns the packed BAM bases (two bases per byte, accessed with bam_seqi).
		//The pointer is valid until the alignment is modified or destroyed.
		const uint8_t* baseData() const
		{
			if (!containsBases()) THROW(ProgrammingException, "BamAlignment does not contain bases, but baseData() used!");
			return bam_get_seq(aln_);
		}

		//Returns the sequence qualities - ASCII encoded in Illumina 1.8 format i.e. 0-41 equals '!"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJ'
		QByteArray qualities() const;
		//Sets the sequence qualities - ASCII encoded in Illumina 1.8 format i.e. 0-41 equals '!"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJ'
		void setQualities(const QByteArray& qualities);
		//Returns the unencoded base qualities. The pointer is valid until the alignment is modified or destroyed.
		const uint8_t* qualityData() const
		{
			if (!containsQualities()) THROW(ProgrammingException, "BamAlignment does not contain qualities, but qualityData() used!");
			return bam_get_qual(aln_);
		}
		//Returns the quality of the n-th base (integer value).
		int quality(int n)const
		{
			if (!containsQualities()) THROW(ProgrammingException, "BamAlignment does not contain qualities, but quality(int) used!");
			return bam_get_qual(aln_)[n];
		}
		//Fills a bit array representing base qualities - a bit is set if the base quality is >= min_baseq
		//the array is of size al.end() - al.start() +1 and by that includes deletions
		void qualities(QBitArray& qualities, int min_baseq, int len) const;

		//Returns a string tag. If the tag is not present, an empty string is returned. If the tag is not a string, i.e. type Z, an exception is thrown.
		QByteArray tag(const QByteArray& tag) const;
		//Returns the BAM storage type of a tag, or '\0' if it is absent.
		char tagType(const QByteArray& tag) const
		{
			if (!containsTags()) THROW(ProgrammingException, "BamAlignment does not contain tags, but tagType(QByteArray) used!");
			const uint8_t* data = bam_aux_get(aln_, tag.constData());
			return data == nullptr ? '\0' : *data;
		}
		//Adds a tag to the alignment.
		void addTag(const QByteArray& tag, char type, const QByteArray& data);
		//Returns a integer tag. If the tag is not present, 0 is returned.
		int tagi(const QByteArray& tag) const;
		//Sets an integer tag. If the tag is already present, its value is replaced.
		void setTagInt(const QByteArray& tag, int value);
		//Removes a tag. Nothing happens if the tag is not present.
		void removeTag(const QByteArray& tag);

		//5mC calls as (zero-based BAM sequence position, ML probability 0-255).
		//Unreported sites and calls without probabilities are omitted.
		QVector<QPair<int, int>> methylation5mC() const
		{
			QVector<QPair<int, int>> calls;
			if (!containsTags() || !containsBases()) return calls;
			if (!bam_aux_get(aln_, "MM") && !bam_aux_get(aln_, "Mm")) return calls;
			hts_base_mod_state* state = hts_base_mod_state_alloc();
			if (!state) return calls;
			if (bam_parse_basemod(aln_, state) == 0)
			{
				int count = 0;
				bam_mods_recorded(state, &count);
				QVector<hts_base_mod> mods(count);
				int pos = 0;
				int found = 0;
				while (count > 0 && (found = bam_next_basemod(aln_, state, mods.data(), count, &pos)) > 0)
				{
					for (int i = 0; i < std::min(found, count); ++i)
					{
						const auto& mod = mods[i];
						if (mod.canonical_base == 'C' && (mod.modified_base == 'm' || mod.modified_base == -27551) && mod.qual >= 0)
							calls.append({pos, mod.qual});
					}
				}
				if (found < 0) calls.clear();
			}
			hts_base_mod_state_free(state);
			return calls;
		}

		/**************************** MATE functions ****************************/

		//return the mate start position (1-based).
		int mateStart() const
		{
			return aln_->core.mpos + 1;
		}
		void setMateStart(int start)
		{
			aln_->core.mpos = start -1;
		}
		//Returns the mate chromosome ID
		int mateChrosomeID() const
		{
			return aln_->core.mtid;
		}
		//Returns if the mate is mapped to the reverse strand
		bool isMateReverseStrand() const
		{
			return aln_->core.flag & BAM_FMREVERSE;
		}
		//Returns if the mate is unmapped, i.e. it is usually ignored.
		bool isMateUnmapped() const
		{
			return aln_->core.flag & BAM_FMUNMAP;
		}

		/**
		  @brief Returns the base and quality at a chromosomal position (1-based). If qualities are skipped, -1 is returned.
		  @note If the base is deleted, '-' with quality 255 is returned. If the base is skipped/soft-clipped, '~' with quality -1 is returned.
          @note If 'index_in_read' is set, the index of the position in the read is returned.
        */
        QPair<char, int> extractBaseByCIGAR(int pos, int* index_in_read=nullptr) const;

		/**
		  @brief Returns the indels at a chromosomal position (1-based) or a range when using the @p indel_window parameter.
		  @note Insertions: The string starts with '+' and then contains the bases (e.g. '+TT'). The position is the base @em before which insersion is located.
		  @note Deletions: the string starts with '-' and then contains the number of bases (e.g. '-2'). The position is the first deleted base.
		*/
		QList<Sequence> extractIndelsByCIGAR(int pos, int indel_window=0) const;

		//Indicates if bases were loaded (for CRAM).
		bool containsBases() const
		{
			return loaded_fields_ & SAM_SEQ;
		}
		//Indicates if qualities were loaded (for CRAM).
		bool containsQualities() const
		{
			return loaded_fields_ & SAM_QUAL;
		}
		//Indicates if tags were loaded (for CRAM).
		bool containsTags() const
		{
			return loaded_fields_ & SAM_AUX;
		}

	protected:
		bam1_t* aln_;
		mutable int length_ = -1;
		mutable bool length_initialized_ = false;
		int loaded_fields_ = 0; //fields loaded (for CRAM)

		//friends
		friend class BamReader;
		friend class BamWriter;
};

//Variant details struct.
struct CPPNGSSHARED_EXPORT VariantDetails
{
	VariantDetails()
		: depth(std::numeric_limits<int>::quiet_NaN())
		, frequency(std::numeric_limits<double>::quiet_NaN())
		, mapq0_frac(std::numeric_limits<double>::quiet_NaN())
		, obs(std::numeric_limits<int>::quiet_NaN())
	{
	}

	int depth;
	double frequency;
	double mapq0_frac;
	int obs;
};

//General information about the BAM/CRAM.
struct BamInfo
{
    QByteArray file_format; //'BAM' or 'CRAM' plus container version
    QByteArray build; //hg38, hg19 or empty
    bool false_duplications_masked = true; //checked for hg38 only
    bool contains_alt_chrs = false;
    bool paired_end;
	QByteArray mapper; //the last mapper listed in the BAM header
	QByteArray mapper_version; //the version of the mapper
};

//C++ wrapper for htslib BAM file access
class CPPNGSSHARED_EXPORT BamReader
{
	public:
		//Default constructor
		BamReader(const QString& bam_file);
        //CRAM Constructor with explicit reference genome
		//reference genome is mandatory for CRAM support
		//'threads' is the number of additional threads used for decompression
        BamReader(const QString& bam_file, QString ref_genome, int threads=1);
		//Destructor
		~BamReader();

		//Optimization of CRAM read times - see https://brentp.github.io/post/cram-speed/
		//Do not load bases into alignments. If the file is not a CRAM file, this has no effect.
        void skipBases();
		//Do not load qualities into alignments. If the file is not a CRAM file, this has no effect.
        void skipQualities();
		//Do not load tags into alignments. If the file is not a CRAM file, this has no effect.
		void skipTags();
		//Used to re-active bases after skipping them. If the file is not a CRAM file, this has no effect.
		void readBases();
		//Used to re-active qualties after skipping them. If the file is not a CRAM file, this has no effect.
		void readQualities();
		//Used to re-active tgs after skipping them. If the file is not a CRAM file, this has no effect.
		void readTags();

		//Returns the BAM header lines
		QByteArrayList headerLines() const;
		//Returns the genome build based on the length of the chr1 (works for human only). Throws an exception if it could not be determined.
		GenomeBuild build() const;
		//Checks if BAM is paired-end by checking the first n reads.
		bool checkIfPairedEnd(int use_reads=200);
		//Returns general information about a BAM file. Note: it changes the region, thus use before setting a region or re-set region afterwards
		BamInfo info();

		//Set region for alignment retrieval (1-based coordinates).
		void setRegion(const Chromosome& chr, int start, int end);

		//Get next alignment and stores it in @p al.
		bool getNextAlignment(BamAlignment& al)
		{
			int res = (iter_!=nullptr) ? sam_itr_next(fp_, iter_, al.aln_) : sam_read1(fp_, header_, al.aln_);
			if (res<-1)
			{
				THROW(FileAccessException, "Could not read next alignment in BAM/CRAM file " + bam_file_);
			}

			al.loaded_fields_ = requested_fields_;
			al.length_initialized_ = false;

			return res>=0;
		}

		//Returns all chromosomes stored in the BAM header.
		const QList<Chromosome>& chromosomes() const;

		//Returns a chromosome based on the chromosome ID. If the chomosome is not found, an ArgumentException is thrown.
		const Chromosome& chromosome(int chr_id) const;

		//Returns the size of a chromosome stored in the BAM header.
		int chromosomeSize(const Chromosome& chr) const;

		//Returns the size sum of all chromosomes stored in the BAM header.
		double genomeSize(bool include_special_chromosomes) const;

		/**
		  @brief Returns the pileup at the given chromosomal position (1-based).
		  @param indel_window The value controls how far up- and down-stream of the given postion, indels are considered to compensate for alignment differences. Indels are not reported when this parameter is set to -1.
		  @param include_not_properly_paired also uses reads which are not properly paired. This flag has to be set when used on long-read data.
		*/
        Pileup getPileup(const Chromosome& chr, int pos, int indel_window = -1, int min_mapq = 1, bool include_not_properly_paired = false, int min_baseq = 13, bool count_fragments=false);

		/**
			@bried Returns the depth/frequency for a variant (start, ref, obs in TSV style). If the depth is 0, quiet_NaN is returned as frequency.
			@param include_not_properly_paired also uses reads which are not properly paired. This flag has to be set when used on long-read data.
		*/
        VariantDetails getVariantDetails(const FastaFileIndex& reference, const Variant& variant, bool include_not_properly_paired, bool count_fragments=false);

		/**
		  @brief Returns indels for a chromosomal range (1-based) and the depth of the region.
		  @param include_not_properly_paired also uses reads which are not properly paired. This flag has to be set when used on long-read data.
		  @note Insertions are prefixed with '+', deletions with '-'.
		*/
        void getIndels(const FastaFileIndex& reference, const Chromosome& chr, int start, int end, QVector<Sequence>& indels, int& depth, double& mapq0_frac, bool include_not_properly_paired, bool count_fragments= false);


	protected:
		QString bam_file_;
		QList<Chromosome> chrs_;
		QHash<Chromosome, int> chrs_sizes_;
		samFile* fp_ = nullptr;
		sam_hdr_t* header_ = nullptr;
		hts_idx_t* index_ = nullptr;
		hts_itr_t* iter_  = nullptr;
		int requested_fields_ = SAM_QNAME | SAM_FLAG | SAM_RNAME | SAM_POS | SAM_MAPQ | SAM_CIGAR | SAM_RNEXT | SAM_PNEXT | SAM_TLEN | SAM_SEQ | SAM_QUAL | SAM_AUX | SAM_RGAUX;

		//Releases resources held by the iterator (index is not cleared)
		void clearIterator();
		void checkChromosomeLengths(const QString& ref_genome);
        void init(const QString& bam_file, QString ref_genome = QString(), int threads = 1);

		//"declared away" methods
		BamReader(const BamReader&) = delete;
		BamReader& operator=(const BamReader&) = delete;

		//friends
		friend class BamWriter;
		friend class BamWriter_Test;
};

#endif // BAMREADER_H
