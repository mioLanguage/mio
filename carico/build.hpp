#ifndef CARICO_BUILD_HPP
#define CARICO_BUILD_HPP
#include"util.hpp"
#include"resolver.hpp"
#include<cstdlib>

namespace carico{
static string exe_dir_of(const string& argv0){
	size_t s=argv0.find_last_of("/\\");
	if(s==string::npos)return ".";
	return argv0.substr(0,s);
}
static string mioc_path(const string& argv0){
	string dir=exe_dir_of(argv0);
#ifdef _WIN32
	string mioc=join_path(dir,"mioc.exe");
	if(!file_exists(mioc))mioc="mioc.exe";
#else
	string mioc=join_path(dir,"mioc");
	if(!file_exists(mioc))mioc="mioc";
#endif
	return mioc;
}
static string shell_quote(const string& s){
#ifndef _WIN32
	string r="'";
	for(char c:s){
		if(c=='\'')r+="'\\''";
		else r+=c;
	}
	r+="'";
	return r;
#else
	if(s.find_first_of(" \t\"")==string::npos)return s;
	string r="\"";
	for(char c:s){if(c=='"'||c=='\\')r+='\\';r+=c;}
	r+="\"";
	return r;
#endif
}
#ifdef _WIN32
static string with_exe(const string& s){
	if(s.size()>=4&&s.substr(s.size()-4)==".exe")return s;
	return s+".exe";
}
#else
static string with_exe(const string& s){return s;}
#endif
static string infer_output(const vector<string>& args){
	for(size_t i=0;i+1<args.size();i++)if(args[i]=="-o")return with_exe(args[i+1]);
	for(const auto& a:args){
		if(a.size()>4&&a.substr(a.size()-4)==".mio")
			return with_exe(a.substr(0,a.size()-4));
	}
	return "";
}
static string run_capture(const string& cmdline){
	string out;
#ifdef _WIN32
	FILE* p=_popen(cmdline.c_str(),"r");
	if(!p)return "";
	char buf[1024];
	while(fgets(buf,sizeof(buf),p))out+=buf;
	_pclose(p);
#else
	FILE* p=popen(cmdline.c_str(),"r");
	if(!p)return "";
	char buf[1024];
	while(fgets(buf,sizeof(buf),p))out+=buf;
	pclose(p);
#endif
	return out;
}
static string parse_mioc_version(const string& out){
	size_t p=out.find("version ");
	if(p==string::npos)return "";
	string rest=trim(out.substr(p+8));
	size_t e=rest.find_first_of(" \t\r\n");
	if(e!=string::npos)rest=rest.substr(0,e);
	return rest;
}
static int carico_build_or_run(const string& cmd,const vector<string>& mioc_args,const string& argv0,string& err){
	LockFile lf;
	if(!read_lock(project_lock_path(),lf,err))return 1;
	vector<string> args=mioc_args;
	if(cmd=="run"){
		for(size_t i=0;i+1<args.size();i++)
			if(args[i]=="-o")args[i+1]=with_exe(args[i+1]);
	}
	string mioc=mioc_path(argv0);
	string mioc_ver=parse_mioc_version(run_capture(shell_quote(mioc)+" -v"));
	for(const auto& p:lf.pkgs){
		if(p.mio_version.empty())continue;
		if(mioc_ver.empty()||!satisfies(mioc_ver,p.mio_version)){
			err="package '"+p.name+"' requires mio "+p.mio_version+", but current mio is "+(mioc_ver.empty()?"unknown":mioc_ver);
			return 1;
		}
	}
	string cmdline=shell_quote(mioc);
	for(const auto& a:args)cmdline+=" "+shell_quote(a);
	for(const auto& p:lf.pkgs){
		string pdir=join_path(carico_pkgs_dir(),p.name+"-"+p.version);
		cmdline+=" --extern "+shell_quote(p.name+"="+pdir);
	}
	printf("+ %s\n",cmdline.c_str());
	int rc=std::system(cmdline.c_str());
	if(rc!=0)return rc;
	if(cmd=="run"){
		string out=infer_output(args);
		if(out.empty()){err="cannot infer output file for 'run'";return 1;}
		printf("+ %s\n",out.c_str());
		rc=std::system(shell_quote(out).c_str());
	}
	return rc;
}
}

#endif
