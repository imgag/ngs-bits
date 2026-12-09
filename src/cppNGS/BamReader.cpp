#include "BamReader.h"
#include "Exceptions.h"
#include "Helper.h"
#include "VersatileFile.h"
#include "RefGenomeService.h"

#include <limits>
#include <new>
#include <htslib/hts_log.h>
/*
External documentation used for the implementation:
- reading BAM file: https://gist.github.com/PoisonAlien/350677acc03b2fbf98aa
- jumping to regions: https://www.biostars.org/p/151053/
- extract qualities: https://github.com/broadinstitute/gamgee/blob/master/gamgee/sam/base_quals.cpp
- replacing CIGAR data: https://github.com/iontorrent/samtools/blob/master/padding.c
- replacing base/quality data with different length: https://github.com/samtools/htslib/issues/672
*/

BamAlignment::BamAlignment()
{
	aln_ = bam_init1();
}

BamAlignment::~BamAlignment()
{
	bam_destroy1(aln_);
}

BamAlignment::BamAlignment(const BamAlignment& rhs)
	: aln_(bam_dup1(rhs.aln_))
	, length_(rhs.length_)
	, length_initialized_(rhs.length_initialized_)
	, loaded_fields_(rhs.loaded_fields_)
{
}

BamAlignment& BamAlignment::operator=(const BamAlignment& rhs)
{
	if (this == &rhs) return *this;

	//Duplicate first so that the current alignment remains valid if allocation fails.
	bam1_t* new_aln = bam_dup1(rhs.aln_);
	if (new_aln==nullptr) throw std::bad_alloc();

	bam_destroy1(aln_);
	aln_ = new_aln;
	length_ = rhs.length_;
	length_initialized_ = rhs.length_initialized_;
	loaded_fields_ = rhs.loaded_fields_;

	return *this;
}

void BamAlignment::setCigarData(const QList<CigarOp>& cigar)
{
	//Create new CIGAR data structure for htslib.
	if (cigar.size() > std::numeric_limits<uint32_t>::max()) throw std::bad_alloc();
	const uint32_t n = static_cast<uint32_t>(cigar.size());
	QVector<uint32_t> cigar2(n);
	for (uint32_t i=0; i<n; ++i)
	{
		cigar2[i] = bam_cigar_gen(cigar[i].Length, cigar[i].Type);
	}

	//write new cigar string
	if (n != aln_->core.n_cigar)
	{
		const uint32_t old_n = aln_->core.n_cigar;
		const int old_tail_offset = aln_->core.l_qname + static_cast<int>(old_n * sizeof(uint32_t));
		const int tail_size = aln_->l_data - old_tail_offset;
		const qint64 new_data_size = static_cast<qint64>(aln_->l_data)
			+ (static_cast<qint64>(n) - old_n) * static_cast<qint64>(sizeof(uint32_t));
		if (new_data_size < 0 || new_data_size > std::numeric_limits<int>::max()) throw std::bad_alloc();

		if (new_data_size > aln_->m_data)
		{
			uint32_t new_capacity = static_cast<uint32_t>(new_data_size);
			kroundup32(new_capacity);
			if (new_capacity < new_data_size) throw std::bad_alloc();

			void* resized = realloc(aln_->data, new_capacity);
			if (resized==nullptr) throw std::bad_alloc();
			aln_->data = static_cast<uint8_t*>(resized);
			aln_->m_data = new_capacity;
		}

		memmove(aln_->data + aln_->core.l_qname + n * sizeof(uint32_t), aln_->data + old_tail_offset, tail_size);
		if (n>0) memcpy(aln_->data + aln_->core.l_qname, cigar2.constData(), n * sizeof(uint32_t));
		aln_->l_data = static_cast<int>(new_data_size);
		aln_->core.n_cigar = n;
	}
	else if (n>0)
	{
		memcpy(aln_->data + aln_->core.l_qname, cigar2.constData(), n * sizeof(uint32_t));
	}
}

QByteArray BamAlignment::cigarDataAsString(bool expand) const
{
	QByteArray output;

	uint32_t* cigar = bam_get_cigar(aln_);
	for (uint32_t i = 0; i<aln_->core.n_cigar; ++i)
	{
		uint32_t len = bam_cigar_oplen(cigar[i]);
		uint32_t base = bam_cigar_opchr(cigar[i]);
		if (expand)
		{
			output.append(QByteArray(len, base));
		}
		else
		{
			output.append(QByteArray::number(len));
			output.append(base);
		}
	}

	return output;
}

bool BamAlignment::cigarIsOnlyInsertion() const
{
	uint32_t* cigar = bam_get_cigar(aln_);
	for (uint32_t i = 0; i<aln_->core.n_cigar; ++i)
	{
		uint32_t op = bam_cigar_op(cigar[i]);
		if (op!=BAM_CINS && op!=BAM_CSOFT_CLIP) return false;
	}

	return true;
}

Sequence BamAlignment::bases() const
{
	if (!containsBases()) THROW(ProgrammingException, "BamAlignment does not contain bases, but bases() used!");
	Sequence output;
	output.resize(aln_->core.l_qseq);

	uint8_t* s = bam_get_seq(aln_);
	for(int i=0; i<aln_->core.l_qseq; ++i)
	{
		output[i] = seq_nt16_str[bam_seqi(s, i)];
	}

	return output;
}

QVector<int> BamAlignment::baseIntegers() const
{
	if (!containsBases()) THROW(ProgrammingException, "BamAlignment does not contain bases, but baseIntegers() used!");

	QVector<int> ints;
	ints.resize(aln_->core.l_qseq);

	uint8_t* s = bam_get_seq(aln_);
	for(int i=0; i<aln_->core.l_qseq; ++i)
	{
		ints[i] = bam_seqi(s, i);
	}
	
	return ints;
}

void BamAlignment::setBases(const Sequence& bases)
{
	//check that length stays the same
    if (aln_->core.l_qseq!=bases.size())
	{
		THROW(NotImplementedException, "BamAlignment::setBases: Setting bases with different length is not implemented!");
	}

	//lookup table to convert char to index (revert seq_nt16_str[]="=ACMGRSVTWYHKDBN")
	static int char_to_base_index[256] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1,  1, -1,  2, -1, -1, -1,  4, -1, -1, -1, -1, -1, -1, 15, -1,
										  -1, -1, -1, -1,  8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1,  1, -1,  2, -1, -1, -1,  4, -1, -1, -1, -1, -1, -1, 15, -1,
										  -1, -1, -1, -1,  8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
										  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

	//process bases
	uint8_t* s = bam_get_seq(aln_);
    for(int i=0; i<bases.size(); ++i)
	{
		//determine base index
		int base_index = char_to_base_index[(int)(bases[i])];
		if (base_index==-1)
		{
			THROW(ProgrammingException, QByteArray("Cannot store character '") + bases[i] + "' in BAM/CRAM file. Only A,C,G,T,N are allowed!");
		}

		const int index = (i>>1); //two bases are stored on one byte => divide index by two via shifting
		uint8_t two_bases = s[index]; //two bases (lower~even index on the left)
		if (i % 2 == 0) //even index
		{
			two_bases = (two_bases & 0xf) | (base_index << 4);
		}
		else //odd index
		{
			two_bases = (two_bases & 0xf0) | base_index;
		}
		s[index] = two_bases;
	}

	/*
	explanation how a base is retrieved by index 'i':
	int index = (i>>1); //two bases are stored on one byte => half index
	int shift = ((~(i)&1)<<2); //0 or 4 (for first/second half of the byte)
	int mask = 0xf; //00001111 (keeps second half of byte);
	int base_index = two_bases >> shift & mask;
	std::cout << "  base_index=" << base_index << "(" << std::bitset<8>(base_index)  << ")" << std::endl;
	std::cout << "  base=" << seq_nt16_str[base_index] << std::endl;
	*/
}

QByteArray BamAlignment::qualities() const
{
	if (!containsQualities()) THROW(ProgrammingException, "BamAlignment does not contain qualities, but qualities() used!");

	QByteArray output;
	output.resize(aln_->core.l_qseq);

	uint8_t* q = bam_get_qual(aln_);
	for(int i=0; i<aln_->core.l_qseq; ++i)
	{
		output[i] = (char)(q[i]+33);
	}

	return output;
}

void BamAlignment::qualities(QBitArray& qualities, int min_baseq, int len) const
{
	qualities.fill(true, len);
	uint8_t* q = bam_get_qual(aln_);

	//position in the alignment (e.g. contains indels)
	int alignment_index = 0;
	//position in the genome (e.g. contains deletions)
	int genome_position_index = 0;

	CigarData cigar = cigarData();
	for(uint32_t i=0; i<cigar.size(); ++i)
	{
		uint32_t op = cigar.opType(i);
		uint32_t len = cigar.opLength(i);

		if (op==BAM_CMATCH)
		{
			for(uint32_t i=0; i < len; ++i)
			{
				if(q[alignment_index] < min_baseq)
				{
					qualities.setBit(genome_position_index, false);
				}
				++alignment_index;
				++genome_position_index;
			}
		}
		else if (op==BAM_CDEL)
		{
			genome_position_index += len;
		}
		else if(op==BAM_CINS)
		{
			alignment_index += len;
		}
		else if(op==BAM_CREF_SKIP)
		{
			genome_position_index += len;
		}
		else if(op==BAM_CSOFT_CLIP)
		{
			alignment_index += len;
		}
	}
}

void BamAlignment::setQualities(const QByteArray& qualities)
{
	//check that length stays the same
    if (aln_->core.l_qseq!=qualities.size())
	{
		THROW(NotImplementedException, "BamAlignment::setQualities: Setting qualities with different length is not implemented!");
	}

	uint8_t* q = bam_get_qual(aln_);
    for(int i=0; i<qualities.size(); ++i)
	{
		q[i] = qualities[i]-33;
	}
}

QByteArray BamAlignment::tag(const QByteArray& tag) const
{
	if (!containsTags()) THROW(ProgrammingException, "BamAlignment does not contain tags, but tag(QByteArray) used!");

	uint8_t* data_raw = bam_aux_get(aln_, tag);
	if (data_raw==nullptr)
	{
		return QByteArray();
	}
	const char* data = reinterpret_cast<const char*>(data_raw);
	if (data[0]!='Z') THROW(ProgrammingException, "BamAlignment::tag: Cannot return string for type '" + QString(data[0]) + "' tag!");
	return QByteArray(data).mid(1);
}

int BamAlignment::tagi(const QByteArray& tag) const
{
	if (!containsTags()) THROW(ProgrammingException, "BamAlignment does not contain tags, but tagi(QByteArray) used!");

	uint8_t* data_raw = bam_aux_get(aln_, tag);
	if (data_raw==nullptr)
	{
		return 0;
	}
	int64_t i = bam_aux2i(bam_aux_get(aln_, tag));
	return i;
}

void BamAlignment::setTagInt(const QByteArray& tag, int value)
{
	if (bam_aux_update_int(aln_, tag.constData(), value)!=0)
	{
		THROW(FileAccessException, "Could not set tag '" + tag + "' to value " + QString::number(value) + " in alignment.");
	}
}

void BamAlignment::removeTag(const QByteArray& tag)
{
	uint8_t* data = bam_aux_get(aln_, tag.constData());
	if (data!=nullptr && bam_aux_del(aln_, data)!=0)
	{
		THROW(FileAccessException, "Could not remove tag '" + tag + "' from alignment.");
	}
}

void BamAlignment::addTag(const QByteArray& tag, char type, const QByteArray& value)
{
	if (bam_aux_append(aln_, tag, type, value.length()+1, reinterpret_cast<const unsigned char*>(value.constData()))==-1)
	{
		THROW(FileAccessException, "Could not add tag '" + tag + "'' with value " + value + " to alignment.");
	}
}

QPair<char, int> BamAlignment::extractBaseByCIGAR(int pos, int* index_in_read) const
{
	int read_pos = 0;
	int genome_pos = start()-1;

	//sometimes reads consist of insertions only > skip them
	if (cigarIsOnlyInsertion()) return qMakePair('~', -1);

	CigarData cigar = cigarData();
	for(uint32_t i=0; i<cigar.size(); ++i)
	{
		uint32_t op = cigar.opType(i);
		uint32_t len = cigar.opLength(i);

		//update positions
		if (op==BAM_CMATCH || op==BAM_CEQUAL || op==BAM_CDIFF)
		{
			genome_pos += len;
			read_pos += len;
		}
		else if(op==BAM_CINS)
		{
			read_pos += len;
		}
		else if(op==BAM_CDEL)
		{
			genome_pos += len;

			//base is deleted
			if (genome_pos>=pos) return qMakePair('-', 255);
		}
		else if(op==BAM_CREF_SKIP) //skipped reference bases (for RNA)
		{
			genome_pos += len;

			//base is skipped
			if (genome_pos>=pos) return qMakePair('~', -1);
		}
		else if(op==BAM_CSOFT_CLIP) //soft-clipped (only at the beginning/end)
		{
			read_pos += len;

			//base is soft-clipped
			//Nb: reads that are mapped in paired end mode and completely soft-clipped (e.g. 7I64S, 71S) keep their original left-most (genomic) position
			if(read_pos>=length())	return qMakePair('~', -1);
		}
		else if(op==BAM_CHARD_CLIP) //hard-clipped (only at the beginning/end)
		{
			//can be ignored as hard-clipped bases are not considered in the position or sequence
		}
		else
		{
			THROW(Exception, "Unknown CIGAR operation " + QString::number(cigar.opTypeAsChar(i)) + "!");
		}

		if (genome_pos>=pos)
		{
			int actual_pos = read_pos - (genome_pos + 1 - pos);
            if (index_in_read!=nullptr)
            {
				(*index_in_read) = actual_pos;
            }
			return qMakePair(base(actual_pos), containsQualities() ? quality(actual_pos) : -1);
		}
	}

	THROW(Exception, "Could not find position " + QString::number(pos) + " in read " + name() + " with start position " + QString::number(start()) + "!");
}

QList<Sequence> BamAlignment::extractIndelsByCIGAR(int pos, int indel_window) const
{
	//init
	QList<Sequence> output;
	bool use_window = (indel_window!=0);
	int window_start = pos - indel_window;
	int window_end = pos + indel_window;

	//look up indels
	int read_pos = 0;
	int genome_pos = start();
	const QByteArray sequence = bases();
	CigarData cigar = cigarData();
	for(uint32_t i=0; i<cigar.size(); ++i)
	{
		uint32_t op = cigar.opType(i);
		uint32_t len = cigar.opLength(i);

		//update positions
		if (op==BAM_CMATCH || op==BAM_CEQUAL || op==BAM_CDIFF) //match or mismatch
		{
			genome_pos += len;
			read_pos += len;
		}
		else if(op==BAM_CINS) //insert
		{
			if ((!use_window && genome_pos==pos) || (use_window && genome_pos>=window_start && genome_pos<=window_end))
			{
				output.append("+" + sequence.mid(read_pos, len));
			}

			read_pos += len;
		}
		else if(op==BAM_CDEL) //deletion
		{
			if ((!use_window && genome_pos==pos) || (use_window && genome_pos>=window_start && genome_pos<=window_end))
			{
				output.append("-" + QByteArray::number(len));
			}
			genome_pos += len;
		}
		else if(op==BAM_CREF_SKIP) //skipped reference bases (for RNA)
		{
			genome_pos += len;
		}
		else if(op==BAM_CSOFT_CLIP) //soft-clipped (only at the beginning/end)
		{
			read_pos += len;
		}
		else if(op==BAM_CHARD_CLIP) //hard-clipped (only at the beginning/end)
		{
			//can be ignored as hard-clipped bases are not considered in the position or sequence
		}
		else
		{
			THROW(Exception, "Unknown CIGAR operation " + QString::number(cigar.opTypeAsChar(i)) + "!");
		}

		//abort if we are behind the indel position
		if ((!use_window && genome_pos>pos) || (use_window && genome_pos>window_end)) break;
	}

	return output;
}

void BamReader::checkChromosomeLengths(const QString& ref_genome)
{
	FastaFileIndex reference(ref_genome);

	int32_t number_chromosomes = header_->n_targets;
	for(int32_t i = 0; i < number_chromosomes; ++i)
	{
		char* name_chromosome = header_->target_name[i];
		Chromosome chr(name_chromosome);
		if (!chr.isAutosome() && !chr.isGonosome()) continue; //check only autosomes and gonosomes

		uint32_t length_chromosome = header_->target_len[i];
		uint32_t length_reference_chromosome = (uint32_t)reference.lengthOf(chr);

		if(length_chromosome != length_reference_chromosome)
		{
			THROW(FileAccessException, "Chromosome lengths of reference genome (" + ref_genome + ") and CRAM file (" + bam_file_ + ") do not match for Chromosome: " + name_chromosome + "!");
		}
	}
}

void BamReader::init(const QString& bam_file, QString ref_genome, int threads)
{
	//open file
	if (fp_==nullptr)
	{
		THROW(FileAccessException, "Could not open  " + bam_file_ + ". sam_open returned errno " + QString::number(errno));
	}

	//apply optimizations
	hts_set_cache_size(fp_, 100*1024*1024); //100MB - helps for repeated queries in nearby regions by avoiding repeated parsing and unpacking of the same BAM/CRAM block
	hts_set_threads(fp_, threads); //extra threads for decompression

	//read header
	header_ = sam_hdr_read(fp_);
	if (header_==nullptr)
	{
		THROW(FileAccessException, "Could not read header from BAM/CRAM file " + bam_file);
	}

	//set reference for CRAM files
	if(fp_->is_cram)
	{
		if (ref_genome.isEmpty()) ref_genome = RefGenomeService::getReferenceGenome();
		int fai = hts_set_fai_filename(fp_, ref_genome.toUtf8().constData());
		if(fai < 0)
		{
			THROW(FileAccessException, "Error while setting reference genome '" + ref_genome + "'for cram file " + bam_file);
		}

		checkChromosomeLengths(ref_genome);
	}

	//parse chromosome names and sizes
	for(int i=0; i<header_->n_targets; ++i)
	{
		Chromosome chr(header_->target_name[i]);
		chrs_ << chr;
		chrs_sizes_[chr] = header_->target_len[i];
	}
}

BamReader::BamReader(const QString& bam_file)
	: bam_file_(Helper::canonicalPath(bam_file))
	, fp_(sam_open(bam_file.toUtf8().constData(), "r"))
{
	//for debugging - attention the htlib debug output is often only written to stderr when the application closes...
	if (fp_==nullptr)
	{
		hts_set_log_level(HTS_LOG_DEBUG);
		fp_ = sam_open(bam_file.toUtf8().constData(), "r");
	}

	init(bam_file);
}

BamReader::BamReader(const QString& bam_file, QString ref_genome, int threads)
	: bam_file_(Helper::canonicalPath(bam_file))
	, fp_(sam_open(bam_file.toUtf8().constData(), "r"))
{
	init(bam_file, ref_genome, threads);
}

BamReader::~BamReader()
{
	clearIterator();
	hts_idx_destroy(index_);
	sam_hdr_destroy(header_);
    hts_close(fp_);
}

void BamReader::skipQualities()
{
	if (!fp_->is_cram) return;

	requested_fields_ = requested_fields_ & ~SAM_QUAL;
	hts_set_opt(fp_, CRAM_OPT_REQUIRED_FIELDS, requested_fields_);
}

void BamReader::skipBases()
{
	if (!fp_->is_cram) return;

	requested_fields_ = requested_fields_ & ~SAM_SEQ;
	hts_set_opt(fp_, CRAM_OPT_REQUIRED_FIELDS, requested_fields_);
}

void BamReader::skipTags()
{
	if (!fp_->is_cram) return;

	requested_fields_ = requested_fields_ & ~SAM_AUX;
	requested_fields_ = requested_fields_ & ~SAM_RGAUX;
	hts_set_opt(fp_, CRAM_OPT_REQUIRED_FIELDS, requested_fields_);
}

void BamReader::readBases()
{
	if (!fp_->is_cram) return;

	requested_fields_ = requested_fields_ | SAM_SEQ;
	hts_set_opt(fp_, CRAM_OPT_REQUIRED_FIELDS, requested_fields_);
}

void BamReader::readQualities()
{
	if (!fp_->is_cram) return;

	requested_fields_ = requested_fields_ | SAM_QUAL;
	hts_set_opt(fp_, CRAM_OPT_REQUIRED_FIELDS, requested_fields_);
}

void BamReader::readTags()
{
	if (!fp_->is_cram) return;

	requested_fields_ = requested_fields_ | SAM_AUX | SAM_RGAUX;
	hts_set_opt(fp_, CRAM_OPT_REQUIRED_FIELDS, requested_fields_);
}

QByteArrayList BamReader::headerLines() const
{
	QByteArrayList output = QByteArray(header_->text).split('\n');

	Helper::trim(output);

	return output;
}

GenomeBuild BamReader::build() const
{
	int chr1_size = chromosomeSize(Chromosome("chr1"));

	if (chr1_size==249250621) return GenomeBuild::HG19;
	if (chr1_size==248956422) return GenomeBuild::HG38;

	THROW(Exception, "Could not determine genome build of BAM file '" + bam_file_ + "'!");
}

bool BamReader::checkIfPairedEnd(int use_reads)
{
	int done = 0;
	clearIterator();
	BamAlignment al;
	while (getNextAlignment(al))
	{
		if (al.isSecondaryAlignment() || al.isSupplementaryAlignment() || al.isUnmapped()) continue;

		if (al.isPaired()) return true;

		++done;
		if (done>=use_reads) break;
	}

	return false;
}

BamInfo BamReader::info()
{
	//we don't need bases and qualities for this method - they are re-enabled at the end
	int requested_fields_before = requested_fields_;
	skipBases();
	skipQualities();
	skipTags();

	BamInfo output;

    //CRAM container version
    VersatileFile f(bam_file_);
    f.open(QFile::ReadOnly);
    QByteArray header = f.read(6);
    if (header.startsWith("CRAM"))
    {
        quint8 major = static_cast<quint8>(header[4]);
        quint8 minor = static_cast<quint8>(header[5]);
        output.file_format = "CRAM "+QByteArray::number(major) + "." + QByteArray::number(minor);
    }
    else
    {
        output.file_format = "BAM";
    }
    f.close();

	//genome build
	try
	{
		output.build = buildToString(build()).toUtf8();
	}
	catch (...) {}

	//paired end
	output.paired_end = checkIfPairedEnd(100);

    //mapper
    QByteArrayList headers = headerLines();
    for(int i=headers.count()-1; i>=0; --i) //last @PG line is the most important
    {
        QByteArray line = headers[i];
        if (!line.startsWith("@PG")) continue;

        if (line.contains("PN:bwa-mem2"))
        {
            output.mapper = "bwa-mem2";
            foreach(const QByteArray& part, line.split('\t'))
            {
                if (part.startsWith("VN:")) output.mapper_version = part.mid(3).trimmed();
            }
            break;
        }
        if (line.contains("PN:bwa"))
        {
            output.mapper = "bwa";
            foreach(const QByteArray& part, line.split('\t'))
            {
                if (part.startsWith("VN:")) output.mapper_version = part.mid(3).trimmed();
            }
            break;
        }
        if (line.contains("ID: DRAGEN SW build"))
        {
            output.mapper = "DRAGEN";
            foreach(const QByteArray& part, line.split('\t'))
            {
                if (part.startsWith("VN:"))
                {
                    QByteArrayList parts = part.mid(3).trimmed().split('.');

                    output.mapper_version = parts.mid(parts.count()-3).join('.');
                }
            }
            break;
        }
        if (line.contains("PN:minimap2"))
        {
            output.mapper = "minimap2";
            foreach(const QByteArray& part, line.split('\t'))
            {
                if (part.startsWith("VN:")) output.mapper_version = part.mid(3).trimmed();
            }
            break;
        }

        if (line.contains("PN:STAR"))
        {
            output.mapper = "STAR";
            foreach(const QByteArray& part, line.split('\t'))
            {
                if (part.startsWith("VN:")) output.mapper_version = part.mid(3).trimmed().replace("STAR_", "");
            }
            break;
        }
    }

    //false duplications masked (checks a masked region. Nothing is mapped there if mased. Works for WES/panel as well because of off-target reads).
	if (output.build=="hg38")
	{
		try
		{
			setRegion("chr21", 5968000, 6160000);
			BamAlignment al;
			while(getNextAlignment(al))
			{
				output.false_duplications_masked = false;
				break;
			}
		}
		catch(...) {} //sometimes an exception is thrown if the range is empty > catch that
	}

    //alt chrs
    foreach(const Chromosome& chr, chromosomes())
    {
        QByteArray name = chr.str().toLower();
        if (name.endsWith("_alt") || name.endsWith("_hap1")) //_alt for hg38, _hap for hg19
        {
            output.contains_alt_chrs = true;
            break;
        }
    }

	requested_fields_ = requested_fields_before;

	return output;
}

void BamReader::setRegion(const Chromosome& chr, int start, int end)
{
	//clear data from previous calls
	clearIterator();

	//load index if not done already
	if (index_==nullptr)
	{
		index_ = sam_index_load(fp_, bam_file_.toUtf8().data());
		if (index_==nullptr)
		{
			THROW(FileAccessException, "Could not load index of BAM/CRAM file " + bam_file_);
		}
	}

	//find chromosome string used in BAM header ('chr1' does not equal '1' for htslib)
	int chr_index = chrs_.indexOf(chr);
	if (chr_index==-1)
	{
		THROW(FileAccessException, "Could not find chromosome '" + chr.str() + "' in BAM/CRAM file " + bam_file_);
	}

	//create iterator for region
	iter_ = sam_itr_queryi(index_, chr_index, start-1, end);
	if (iter_==nullptr)
	{
		QByteArray region_str = chrs_[chr_index].str() + ":" + QByteArray::number(start) + "-" + QByteArray::number(end);
		QByteArray extra;
		foreach(const Chromosome& chr, chrs_)
		{
			extra += chr.str();
		}
		THROW(FileAccessException, "Could not create iterator for region query " + region_str + " in BAM/CRAM file " + bam_file_ + extra);
	}
}

const QList<Chromosome>& BamReader::chromosomes() const
{
	return chrs_;
}

const Chromosome& BamReader::chromosome(int chr_id) const
{
	if (chr_id<0 || chr_id>=chrs_.size()) THROW(ArgumentException, "Chromosome ID '" + QString::number(chr_id) + "' out of bounds in BAM/CRAM file " + bam_file_);

	return chrs_[chr_id];
}

int BamReader::chromosomeSize(const Chromosome& chr) const
{
	if (!chrs_sizes_.contains(chr)) THROW(ArgumentException, "Chromosome '" + chr.str() + "' not known in BAM/CRAM file " + bam_file_);

	return chrs_sizes_[chr];
}

double BamReader::genomeSize(bool include_special_chromosomes) const
{
	double sum = 0.0;
	foreach(const Chromosome& c, chrs_)
	{
		if (c.isNonSpecial() || include_special_chromosomes)
		{
			sum += chromosomeSize(c);
		}
	}
	return sum;
}

void BamReader::clearIterator()
{
	bam_itr_destroy(iter_);

	iter_ = nullptr;
}

Pileup BamReader::getPileup(const Chromosome& chr, int pos, int indel_window, int min_mapq, bool include_not_properly_paired, int min_baseq, bool count_fragments)
{
	//init
	Pileup output;
	int reads_mapped = 0;
	int reads_mapq0 = 0;

	//we don't need qualities for this method - they are re-enabled at the end
	int requested_fields_before = requested_fields_;
	if (min_baseq<=0) skipQualities();
	skipTags();

	//restrict to region
	setRegion(chr, pos, pos);

	QHash<QByteArray, QPair<char, int>> read_names;
	//iterate through all alignments and create counts
	BamAlignment al;
	while (getNextAlignment(al))
	{
		if (al.isSecondaryAlignment() || al.isSupplementaryAlignment() || al.isDuplicate() || al.isUnmapped()) continue;
		if (!al.isProperPair() && !include_not_properly_paired) continue;

		reads_mapped += 1;
		if (al.mappingQuality()==0) reads_mapq0 += 1;

		if (al.mappingQuality()<min_mapq) continue;

        if (count_fragments)
		{
            //check previously counted read: if differing bases count higher quality remove if same quality
			QByteArray name = al.name();
			if (read_names.contains(name))
            {
				QPair<char, int> base_read1 = read_names.value(name);
                QPair<char, int> base_read2 = al.extractBaseByCIGAR(pos);

                if (base_read1.first != base_read2.first)
                {
                    if (base_read1.first == '-' || base_read2.first == '-')
                    {
                        //don't count either read if they disagree between base or deletion
                        output.dec(base_read1.first);
                    }
                    else if (base_read1.second < base_read2.second)
                    {
                        //if they disagree in base count the higher quality
                        output.dec(base_read1.first);
                        output.inc(base_read2.first);
                    }
                }
				read_names.remove(name); //read info won't be used again after second read is handled: remove to save RAM
                continue;
            }
			read_names.insert(name, al.extractBaseByCIGAR(pos));
        }

		//snps
		QPair<char, int> base = al.extractBaseByCIGAR(pos);
        if (base.second>=min_baseq)
		{
			output.inc(base.first);
		}

		//indels
		if (indel_window>=0)
		{
			output.addIndels(al.extractIndelsByCIGAR(pos, indel_window));
		}
	}

	output.setMapq0Frac((double)reads_mapq0 / reads_mapped);

	requested_fields_ = requested_fields_before;

	return output;
}


VariantDetails BamReader::getVariantDetails(const FastaFileIndex& reference, const Variant& variant, bool include_not_properly_paired, bool count_fragments)
{
	VariantDetails output;

	if (variant.isSNV()) //SVN
	{
        Pileup pileup = getPileup(variant.chr(), variant.start(), -1, 1, include_not_properly_paired, 13, count_fragments);
		output.depth = pileup.depth(true);
		if (output.depth!=0)
		{
			output.obs = pileup.countOf(variant.obs()[0]);
			output.frequency = output.obs / (double)output.depth;
		}
		output.mapq0_frac = pileup.mapq0Frac();
	}
	else //indel
	{
		//determine region of interest for indel (important for repeat regions where more than one alignment is possible)
		QPair<int, int> reg = Variant::indelRegion(variant.chr(), variant.start(), variant.end(), variant.ref(), variant.obs(), reference);
		//qDebug() << "VAR:" << variant;
		//qDebug() << "REG:" << reg.first << reg.second;

		//get indels from region
		QVector<Sequence> indels;
        getIndels(reference, variant.chr(), reg.first-1, reg.second+1, indels, output.depth, output.mapq0_frac, include_not_properly_paired, count_fragments);
		//qDebug() << "INDELS:" << indels.join(" ");

		Variant variant_normalized = variant;
		variant_normalized.normalize("-");

		//count indels
		if (variant_normalized.ref()!="-" && variant_normalized.obs()!="-")
		{
			int c_ins = 0;
			int c_del = 0;
			foreach(const Sequence& indel, indels)
			{
				if (indel[0]=='+') ++c_ins;
				else if (indel[0]=='-') ++c_del;

			}
			output.obs = std::min(c_ins, c_del);
		}
		else if (variant_normalized.ref()=="-")
		{
			output.obs = indels.count("+" + variant_normalized.obs());
		}
		else
		{
			output.obs = indels.count("-" + variant_normalized.ref());
		}

		//we might count more indels than depth because of the window - correct that
		output.frequency = std::min(1.0, output.obs / (double)output.depth);
	}

	return output;
}


void BamReader::getIndels(const FastaFileIndex& reference, const Chromosome& chr, int start, int end, QVector<Sequence>& indels, int& depth, double& mapq0_frac, bool include_not_properly_paired, bool count_fragments)
{
	//init
	indels.clear();
	depth = 0;
	int reads_mapped = 0;
	int reads_mapq0 = 0;

	//we don't need qualities for this method - they are re-enabled at the end
	int requested_fields_before = requested_fields_;
	skipQualities();
	skipTags();

	//restrict to region
	setRegion(chr, start, end);
	QHash<QByteArray, QPair<QByteArray, int>> read_names;
    QList<int> indels_to_remove;
	//iterate through all alignments and create counts
	BamAlignment al;
	while (getNextAlignment(al))
	{
		//skip low-quality reads
		if (al.isDuplicate()) continue;
        if (!al.isProperPair() && !include_not_properly_paired) continue;
        if (al.isSecondaryAlignment() || al.isSupplementaryAlignment()) continue;
        if (al.isUnmapped()) continue;

		reads_mapped += 1;
		if (al.mappingQuality()==0)
		{
			reads_mapq0 += 1;
			continue;
		}


		//skip reads that do not span the whole region
        if (al.start()>start || al.end()<end ) continue;
		++depth;

        QByteArray read_variant = "NONE";
        int indels_variant_idx = -1;

		//run time optimization: skip reads that do not contain Indels
		bool contains_indels_refskip = false;
		CigarData cigar = al.cigarData();
		for(uint32_t i=0; i<cigar.size(); ++i)
		{
			uint32_t op = cigar.opType(i);
			if (op==BAM_CINS || op==BAM_CDEL || op==BAM_CREF_SKIP)
			{
				contains_indels_refskip = true;
				break;
			}
		}
        if (!contains_indels_refskip)
        {
            if (count_fragments)
            {
				QByteArray name = al.name();
				if (read_names.contains(name))
                {
                    //reads don't agree remove both from count
					if (read_names.value(name).first != read_variant)
                    {
                        depth -= 2;
						indels_to_remove.append(read_names.value(name).second);
						read_names.remove(name);
                    }
                    {
						read_names.remove(name);
                        --depth;
                    }
                }
                else
                {
					read_names.insert(name, qMakePair(read_variant, indels_variant_idx));
                }
            }
            continue;
        }



		//look up indels
		int read_pos = 0;
		int genome_pos = al.start();
		CigarData cigar2 = al.cigarData();
		for(uint32_t i=0; i<cigar2.size(); ++i)
		{
			uint32_t op = cigar2.opType(i);
			uint32_t len = cigar2.opLength(i);

			//update positions
			if (op==BAM_CMATCH || op==BAM_CEQUAL || op==BAM_CDIFF)
			{
				genome_pos += len;
				read_pos += len;
			}
			else if(op==BAM_CINS)
			{
				if (genome_pos>=start && genome_pos<=end)
				{
                    indels_variant_idx = indels.count();
					read_variant = QByteArray("+") + al.bases().mid(read_pos, len);
                    indels.append(read_variant);

				}
				read_pos += len;
			}
			else if(op==BAM_CDEL)
			{
				if (genome_pos>=start && genome_pos<=end)
				{
                    indels_variant_idx = indels.count();
					read_variant = "-" + reference.seq(chr.str(), genome_pos, len);
                    indels.append(read_variant);

				}
				genome_pos += len;
			}
			else if(op==BAM_CREF_SKIP) //skipped reference bases (for RNA)
			{
				//remove read from depth if ref_skip spans indel region:
				if (genome_pos<=start && (genome_pos+(int)len)>=end)
				{
					// revert depth count:
					depth--;
				}

				genome_pos += len;
			}
			else if(op==BAM_CSOFT_CLIP) //soft-clipped (only at the beginning/end)
			{
				read_pos += len;
			}
			else if(op==BAM_CHARD_CLIP) //hard-clipped (only at the beginning/end)
			{
				//can be ignored as hard-clipped bases are not considered in the position or sequence
			}
			else
			{
				THROW(Exception, "Unknown CIGAR operation " + QString::number(cigar.opTypeAsChar(i)) + "!");
			}
		}

        if (count_fragments)
        {
            if (read_names.contains(al.name()))
            {
                //reads don't agree remove both from count
                if (read_names.value(al.name()).first != read_variant)
                {
                    depth -= 2;
                    indels_to_remove.append(read_names.value(al.name()).second);
                }
                else // if they agree remove only the second one
                {
                    --depth;
                    indels_to_remove.append(indels_variant_idx);
                }
                read_names.remove(al.name());
            }
            else
            {
                read_names.insert(al.name(), qMakePair(read_variant, indels_variant_idx));
            }
        }
	}

    std::sort(indels_to_remove.begin(), indels_to_remove.end());
    std::reverse(indels_to_remove.begin(), indels_to_remove.end());

    foreach(int idx, indels_to_remove)
    {
        if (idx == -1) continue;
        indels.remove(idx);
    }

	mapq0_frac = (double)reads_mapq0 / reads_mapped;

	requested_fields_ = requested_fields_before;
}


