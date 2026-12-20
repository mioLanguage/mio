#ifndef CARICO_UTIL_HPP
#define CARICO_UTIL_HPP
#include<string>
#include<vector>
#include<fstream>
#include<sstream>
#include<filesystem>
#include<algorithm>
#include<cstdio>
#define TOML_EXCEPTIONS 0
#include"vendor/toml.hpp"
using std::string;
using std::vector;
namespace fs=std::filesystem;

namespace carico{
static inline bool file_exists(const string& p){
	return fs::exists(p);
}
static inline bool is_dir(const string& p){
	return fs::is_directory(p);
}
static inline string read_file(const string& p){
	std::ifstream in(p,std::ios::binary);
	if(!in)return "";
	std::ostringstream ss;
	ss<<in.rdbuf();
	return ss.str();
}
static inline bool write_file(const string& p,const string& data){
	std::ofstream out(p,std::ios::binary);
	if(!out)return false;
	out<<data;
	return true;
}
static inline string trim(const string& s){
	size_t b=s.find_first_not_of(" \t\r\n");
	if(b==string::npos)return "";
	size_t e=s.find_last_not_of(" \t\r\n");
	return s.substr(b,e-b+1);
}
static inline vector<string> split(const string& s,char delim){
	vector<string> out;
	string cur;
	for(char c:s){
		if(c==delim){out.push_back(cur);cur.clear();}
		else cur+=c;
	}
	out.push_back(cur);
	return out;
}
static inline string join_path(const string& a,const string& b){
	if(a.empty())return b;
	if(a.back()=='/'||a.back()=='\\')return a+b;
	return a+"/"+b;
}
static inline bool make_dirs(const string& p){
	if(p.empty())return true;
	if(fs::exists(p))return fs::is_directory(p);
	return fs::create_directories(p);
}
static inline string home_dir(){
	const char* h=getenv("USERPROFILE");
	if(h&&*h)return h;
	h=getenv("HOME");
	if(h&&*h)return h;
	return ".";
}
static inline string carico_cache_dir(){
	return join_path(home_dir(),".carico");
}
static inline string carico_pkgs_dir(){
	return join_path(carico_cache_dir(),"packages");
}
static inline string carico_bin_dir(){
	return join_path(carico_cache_dir(),"bin");
}
static inline string carico_temp_dir(){
	return fs::temp_directory_path().string();
}
static inline string carico_config_json_path(){
	return join_path(carico_cache_dir(),"config.json");
}
static inline string carico_packages_json_path(){
	return join_path(carico_cache_dir(),"packages.json");
}
static inline string to_lower(const string& s){
	string r=s;
	for(auto& c:r)if(c>='A'&&c<='Z')c+=('a'-'A');
	return r;
}
static inline string norm_url_base(const string& u){
	string r=u;
	while(!r.empty()&&(r.back()=='/'||r.back()=='\\'))r.pop_back();
	return r;
}
}

#endif