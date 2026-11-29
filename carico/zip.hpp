#ifndef CARICO_ZIP_HPP
#define CARICO_ZIP_HPP
#include"util.hpp"
#include"vendor/miniz.h"

namespace carico{
static bool path_is_within(const fs::path& base,const fs::path& p){
	auto b=base.begin(),be=base.end();
	auto q=p.begin();
	for(;b!=be;++b,++q){
		if(q==p.end())return false;
		if(*b!=*q)return false;
	}
	return true;
}
// 解压 zip 文件到 dest_dir，返回是否成功。
// 使用 miniz 的 reader API，逐文件解压到磁盘。
static bool zip_extract_all(const string& zip_path,const string& dest_dir,string& err){
	mz_zip_archive za;
	memset(&za,0,sizeof(za));
	if(!mz_zip_reader_init_file(&za,zip_path.c_str(),0)){
		err="failed to open zip archive: "+zip_path;
		return false;
	}
	size_t n=mz_zip_reader_get_num_files(&za);
	fs::path base=fs::absolute(dest_dir);
	for(size_t i=0;i<n;i++){
		char name_buf[4096];
		if(!mz_zip_reader_get_filename(&za,i,name_buf,sizeof(name_buf))){
			err="failed to read filename for entry";
			mz_zip_reader_end(&za);
			return false;
		}
		string rel=name_buf;
		if(rel.empty())continue;
		fs::path out=base/rel;
		fs::path abs_out=fs::absolute(out);
		if(!path_is_within(base,abs_out)){
			err="zip entry escapes destination: "+rel;
			mz_zip_reader_end(&za);
			return false;
		}
		if(mz_zip_reader_is_file_a_directory(&za,i)){
			fs::create_directories(out);
			continue;
		}
		fs::create_directories(out.parent_path());
		if(!mz_zip_reader_extract_to_file(&za,i,out.string().c_str(),0)){
			err="failed to extract entry: "+rel;
			mz_zip_reader_end(&za);
			return false;
		}
	}
	mz_zip_reader_end(&za);
	return true;
}
}

#endif