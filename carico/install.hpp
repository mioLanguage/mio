#ifndef CARICO_INSTALL_HPP
#define CARICO_INSTALL_HPP
#include"util.hpp"
#include"http.hpp"
#include"zip.hpp"
#include"sha256.hpp"
#include"registry.hpp"
#include"config.hpp"
#include"lock.hpp"
#include<map>
#include<deque>
#include<cstdlib>
using std::map;
using std::deque;
using std::pair;

namespace carico{
static string project_lock_path(){
	return "carico.lock";
}
struct InstallOptions{
	vector<string> enable;
	bool enable_all=false;
};
// ===== 版本约束匹配 =====
static int major_of(const string& v){
	string core=v;
	size_t dash=core.find('-');
	if(dash!=string::npos)core=core.substr(0,dash);
	size_t dot=core.find('.');
	if(dot==string::npos)return parse_int(core);
	return parse_int(core.substr(0,dot));
}
static string upper_bound_caret(const string& base){
	vector<string> p=split(base,'.');
	if(!p.empty()&&parse_int(p[0])>0)return std::to_string(parse_int(p[0])+1)+".0.0";
	if(p.size()>1&&parse_int(p[1])>0)return "0."+std::to_string(parse_int(p[1])+1)+".0";
	int patch=p.size()>2?parse_int(p[2]):0;
	return "0.0."+std::to_string(patch+1);
}
static string upper_bound_tilde(const string& base){
	vector<string> p=split(base,'.');
	if(p.size()>=2)return std::to_string(parse_int(p[0]))+"."+std::to_string(parse_int(p[1])+1)+".0";
	if(p.size()==1)return std::to_string(parse_int(p[0])+1)+".0.0";
	return "0.0.0";
}
static bool satisfies_one(const string& version,const string& c){
	if(c.empty())return true;
	if(c[0]=='=')return compare_version(version,c.substr(1))==0;
	if(c[0]=='^'){
		string base=c.substr(1);
		if(compare_version(version,base)<0)return false;
		return compare_version(version,upper_bound_caret(base))<0;
	}
	if(c[0]=='~'){
		string base=c.substr(1);
		if(compare_version(version,base)<0)return false;
		return compare_version(version,upper_bound_tilde(base))<0;
	}
	if(c[0]=='>'){
		if(c.size()>1&&c[1]=='=')return compare_version(version,c.substr(2))>=0;
		return compare_version(version,c.substr(1))>0;
	}
	if(c[0]=='<'){
		if(c.size()>1&&c[1]=='=')return compare_version(version,c.substr(2))<=0;
		return compare_version(version,c.substr(1))<0;
	}
	return compare_version(version,c)==0;
}
static bool satisfies(const string& version,const string& req){
	string r=trim(req);
	if(r.empty())return true;
	for(const string& part:split(r,',')){
		if(!satisfies_one(version,trim(part)))return false;
	}
	return true;
}
// ===== 下载解压 =====
struct ResolvedPkg{
	string name;
	string version;
	string sha256;
	string mio_version;
	string url;
	vector<string> subp;
	vector<string> deps;
};
static bool install_package(const ResolvedPkg& rp,const map<string,vector<string>>& installed,string& err){
	string dest=join_path(carico_pkgs_dir(),rp.name+"-"+rp.version);
	bool fresh=false;
	if(!is_dir(dest)){
		if(!make_dirs(carico_cache_dir())){err="cannot create cache dir";return false;}
		if(!make_dirs(carico_pkgs_dir())){err="cannot create packages dir";return false;}
		string pkg_path=join_path(carico_temp_dir(),rp.name+"-"+rp.version+".miopkg");
		printf("downloading %s\n",rp.url.c_str());
		if(!http_download_to_file(rp.url,pkg_path,err))return false;
		if(!rp.sha256.empty()){
			printf("verifying %s\n",rp.name.c_str());
			string got=sha256_file_hex(pkg_path,err);
			if(got.empty()){fs::remove(pkg_path);return false;}
			if(to_lower(got)!=to_lower(rp.sha256)){
				fs::remove(pkg_path);
				err="sha256 mismatch for "+rp.name+": expected "+rp.sha256+", got "+got;
				return false;
			}
		}
		printf("extracting %s\n",rp.name.c_str());
		bool ok=zip_extract_all(pkg_path,dest,err);
		fs::remove(pkg_path);
		if(!ok)return false;
		fresh=true;
	}else{
		bool known=false;
		auto it=installed.find(rp.name);
		if(it!=installed.end())
			for(const auto& v:it->second)if(v==rp.version){known=true;break;}
		if(known)printf("already installed %s %s\n",rp.name.c_str(),rp.version.c_str());
	}
	for(const auto& s:rp.subp){
		string sub_zip=join_path(dest,s+".miopkg");
		string sub_dest=join_path(dest,join_path("subp",s));
		if(!file_exists(sub_zip)){err="subpackage '"+s+"' not found in '"+rp.name+"'";return false;}
		if(is_dir(sub_dest))continue;
		printf("enabling subpackage %s.%s\n",rp.name.c_str(),s.c_str());
		if(!zip_extract_all(sub_zip,sub_dest,err))return false;
		fs::remove(sub_zip);
	}
	if(fresh)printf("installed %s %s\n",rp.name.c_str(),rp.version.c_str());
	return true;
}
// ===== 递归依赖解析（菱形依赖按 Rust 规则：同 major 只留最高，跨 major 共存） =====
static bool resolve_all(const vector<Dependency>& roots,const InstallOptions& opt,vector<ResolvedPkg>& out,string& err){
	map<string,vector<PackageVersion>> cache;
	map<string,map<int,PackageVersion>> resolved;
	deque<pair<string,string>> queue;
	for(const auto& r:roots)queue.push_back({to_lower(trim(r.name)),trim(r.version)});
	while(!queue.empty()){
		pair<string,string> item=queue.front();queue.pop_front();
		string name=to_lower(trim(item.first));
		string req=trim(item.second);
		if(name.empty())continue;
		bool done=false;
		auto it=resolved.find(name);
		if(it!=resolved.end()){
			for(auto& kv:it->second)if(satisfies(kv.second.version,req)){done=true;break;}
		}
		if(done)continue;
		auto ci=cache.find(name);
		if(ci==cache.end()){
			vector<PackageVersion> vs;
			if(!fetch_index(name,vs,err))return false;
			ci=cache.emplace(name,std::move(vs)).first;
		}
		const PackageVersion* best=nullptr;
		for(const auto& v:ci->second){
			if(v.yanked)continue;
			if(!satisfies(v.version,req))continue;
			if(!best||compare_version(best->version,v.version)<0)best=&v;
		}
		if(!best){err="no version of '"+name+"' satisfies '"+req+"'";return false;}
		int mj=major_of(best->version);
		auto& byMajor=resolved[name];
		auto bm=byMajor.find(mj);
		if(bm!=byMajor.end()&&compare_version(bm->second.version,best->version)>=0)best=&bm->second;
		byMajor[mj]=*best;
		for(const auto& d:best->deps)queue.push_back({d.name,d.req});
	}
	for(auto& nameByMajor:resolved){
		const string& name=nameByMajor.first;
		for(auto& mjPv:nameByMajor.second){
			const PackageVersion& pv=mjPv.second;
			ResolvedPkg rp;
			rp.name=name;rp.version=pv.version;rp.sha256=pv.sha256;
			rp.mio_version=pv.mio_version;rp.url=pv.url;
			for(const auto& d:pv.deps)rp.deps.push_back(d.name);
			if(opt.enable_all){
				for(const auto& s:pv.subp)rp.subp.push_back(s.name);
			}else{
				for(const auto& en:opt.enable)
					for(const auto& s:pv.subp)if(s.name==en)rp.subp.push_back(en);
			}
			out.push_back(rp);
		}
	}
	return true;
}
// 读取 packages.json，得到 name -> 已安装版本列表。
static bool read_packages_index(map<string,vector<string>>& out){
	out.clear();
	string txt=read_file(carico_packages_json_path());
	if(txt.empty())return true;
	json j;
	try{j=json::parse(txt);}catch(...){return false;}
	if(j.contains("packages")&&j["packages"].is_array()){
		for(const auto& e:j["packages"]){
			if(!e.is_object())continue;
			string name=e.value("name","");
			string ver=e.value("version","");
			if(!name.empty()&&!ver.empty())out[name].push_back(ver);
		}
	}
	return true;
}
// 扫描 packages 目录，生成 packages.json（名称、版本、真实目录、子包）。
static bool write_packages_index(const vector<ResolvedPkg>& pkgs,string& err){
	json root=json::object();
	json arr=json::array();
	for(const auto& p:pkgs){
		string pdir=join_path(carico_pkgs_dir(),p.name+"-"+p.version);
		if(!is_dir(pdir))continue;
		json pkg=json::object();
		pkg["name"]=p.name;
		pkg["version"]=p.version;
		pkg["path"]=pdir;
		json subs=json::array();
		for(const auto& s:p.subp)subs.push_back(s);
		if(!subs.empty())pkg["subp"]=subs;
		arr.push_back(pkg);
	}
	root["packages"]=arr;
	if(!make_dirs(carico_cache_dir())){err="cannot create cache dir";return false;}
	return write_file(carico_packages_json_path(),root.dump());
}
// 安装所有已解析的包，并整体重写锁文件。
static bool install_resolved(const vector<ResolvedPkg>& pkgs,string& err){
	map<string,vector<string>> installed;
	read_packages_index(installed);
	for(const auto& rp:pkgs){
		if(!install_package(rp,installed,err))return false;
	}
	LockFile lf;
	for(const auto& rp:pkgs){
		LockedPkg lp;
		lp.name=rp.name;lp.version=rp.version;lp.sha256=rp.sha256;
		lp.mio_version=rp.mio_version;lp.subp=rp.subp;lp.deps=rp.deps;
		lf.upsert(lp);
	}
	if(!write_lock(project_lock_path(),lf,err))return false;
	return write_packages_index(pkgs,err);
}
// 添加一个包：解析依赖图 -> 写入 carico.toml -> 安装并写锁。
static bool add_package(const string& raw_name,const string& version,const InstallOptions& opt,string& err){
	string name=to_lower(trim(raw_name));
	if(name.empty()){err="empty package name";return false;}
	vector<Dependency> roots;roots.push_back({name,version});
	vector<ResolvedPkg> pkgs;
	if(!resolve_all(roots,opt,pkgs,err))return false;
	string resolved_ver;
	for(const auto& rp:pkgs)if(rp.name==name)resolved_ver=rp.version;
	if(resolved_ver.empty()){err="failed to resolve '"+name+"'";return false;}
	if(!add_dependency_to_config("carico.toml",name,resolved_ver,err))return false;
	if(!install_resolved(pkgs,err))return false;
	printf("added %s %s\n",name.c_str(),resolved_ver.c_str());
	return true;
}
// 根据 carico.toml 安装所有依赖。
static bool install_all(const InstallOptions& opt,string& err){
	ProjectConfig cfg;
	if(!read_config("carico.toml",cfg,err))return false;
	if(cfg.deps.empty()){
		printf("no dependencies in carico.toml\n");
		return true;
	}
	vector<ResolvedPkg> pkgs;
	if(!resolve_all(cfg.deps,opt,pkgs,err))return false;
	return install_resolved(pkgs,err);
}
static string exe_dir_of(const string& argv0){
	size_t s=argv0.find_last_of("/\\");
	if(s==string::npos)return ".";
	return argv0.substr(0,s);
}
static string shell_quote(const string& s){
	if(s.find_first_of(" \t\"")==string::npos)return s;
	string r="\"";
	for(char c:s){if(c=='"'||c=='\\')r+='\\';r+=c;}
	r+="\"";
	return r;
}
// Windows 下 mioc 对 -o 不补 .exe，这里统一补全；其它平台恒等。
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
// 运行命令并捕获 stdout，失败返回空串。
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
// 从 "mio version 3.7" 输出中提取 "3.7"。
static string parse_mioc_version(const string& out){
	size_t p=out.find("version ");
	if(p==string::npos)return "";
	string rest=trim(out.substr(p+8));
	size_t e=rest.find_first_of(" \t\r\n");
	if(e!=string::npos)rest=rest.substr(0,e);
	return rest;
}
// 安装依赖后调用 mioc 编译（run 额外运行产物）。
static int carico_build_or_run(const string& cmd,const vector<string>& mioc_args,const string& argv0,string& err){
	LockFile lf;
	if(!read_lock(project_lock_path(),lf,err))return 1;
	vector<string> args=mioc_args;
	if(cmd=="run"){
		for(size_t i=0;i+1<args.size();i++)
			if(args[i]=="-o")args[i+1]=with_exe(args[i+1]);
	}
	string dir=exe_dir_of(argv0);
#ifdef _WIN32
	string mioc=join_path(dir,"mioc.exe");
	if(!file_exists(mioc))mioc="mioc.exe";
#else
	string mioc=join_path(dir,"mioc");
	if(!file_exists(mioc))mioc="mioc";
#endif
	// 校验每个包的 mio 版本约束。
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