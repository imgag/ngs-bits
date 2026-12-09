### BamHaplotag tool help
	BamHaplotag (2026_06-340-g63206adf)
	
	Assigns long reads to haplotypes and phases unphased variants by the assigned reads.
	
	Combines 'whatshap haplotag' and 'whatshap haplotagphase':
	1) Haplotagging: Each read is assigned to the haplotype (HP tag) and phase set (PS tag) supported by most heterozygous phased variants (GT '0|1' or '1|0' with PS) of the VCF file.
	   Alleles are detected by re-alignment of the read sequence around the variant to the haplotypes of the two genotype alleles (REF and ALT for '0/1'), as in whatshap.
	   Phased multi-allelic variants (e.g. GT '1|2') are used for tagging as well.
	2) Phasing: Unphased heterozygous PASS variants (GT '0/1', or e.g. '1/2' for multi-allelic variants) are phased by the alleles observed in the tagged reads, if enough reads agree on phase set and orientation.
	3) Re-tagging: The reads are tagged again in a second pass over the BAM/CRAM file, using the phased variants of the VCF file and the variants phased in step 2.
	   This tags reads that cover no phased variant of the input, e.g. reads that only cover indels phased in step 2. Use 'single_pass' to skip it (output BAM/CRAM written in the first pass).
	Phased variants and all other VCF records are written unchanged. HP/PS/PC/PQ tags of previous runs are removed from all reads.
	Only the first sample of the VCF file is used.
	
	Mandatory parameters:
	  -in <file>             Input BAM/CRAM file (sorted by position).
	  -vcf <file>            Input VCF file with phased variants (plain text or gzipped).
	  -out <file>            Output BAM/CRAM file with haplotype tags.
	  -out_vcf <file>        Output VCF file with phased variants.
	
	Optional parameters:
	  -ref <file>            Reference genome FASTA file. If unset, 'reference_genome' from the 'settings.ini' file is used.
	                         Default value: ''
	  -min_mapq <int>        Minimum mapping quality of reads used for tagging and phasing.
	                         Default value: '20'
	  -window <int>          Number of reference bases left and right of a variant used for allele detection by re-alignment.
	                         Default value: '10'
	  -read_min_frac <float> Minimum fraction of detected phased variants of a read that support the assigned haplotype (reads with ties are never tagged).
	                         Default value: '0'
	  -var_min_frac <float>  Minimum fraction of votes of tagged reads for phase set and orientation of an unphased variant.
	                         Default value: '0.7'
	  -var_min_reads <int>   Minimum number of tagged reads that vote for phase set and orientation of an unphased variant.
	                         Default value: '1'
	  -tag_supplementary     Tag supplementary alignments independently (by their own variants). By default, they are not tagged.
	                         Default value: 'false'
	  -single_pass           One pass over the BAM/CRAM file: reads are tagged only with the phased variants of the input VCF (no re-tagging with the variants phased by the tagged reads).
	                         Default value: 'false'
	  -threads <int>         Number of threads used.
	                         Default value: '1'
	
	Special parameters:
	  --help                 Shows this help and exits.
	  --version              Prints version and exits.
	  --changelog            Prints changeloge and exits.
	  --tdx                  Writes a Tool Definition Xml file. The file name is the application name with the suffix '.tdx'.
	  --settings [file]      Settings override file (no other settings files are used).
	
### BamHaplotag changelog
	BamHaplotag 2026_06-340-g63206adf
	
	2026-12-09 Phasing of multi-allelic variants (e.g. GT '1/2').
	2026-12-05 Initial version.
[back to ngs-bits](https://github.com/imgag/ngs-bits)