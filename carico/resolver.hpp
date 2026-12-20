#ifndef CARICO_RESOLVER_HPP
#define CARICO_RESOLVER_HPP
#include"registry.hpp"
#include"config.hpp"
#include"lock.hpp"
#include<map>
#include<deque>
#include<algorithm>
using std::map;
using std::deque;
using std::pair;

namespace carico{
struct InstallOptions{
	vector<string> enable;
	bool enable_all=false;
	bool force=false;
};
struct ResolvedPkg{
	string name;
	string version;
	string sha256;
	string mio_version;
	string url;
	vector<string> subp;
	vector<string> deps;
};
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
static bool resolve_all(const vector<Dependency>& roots,const InstallOptions& opt,vector<ResolvedPkg>& out,string& err){
	out.clear();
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
			if(v.yanked||!satisfies(v.version,req))continue;
			if(!best||compare_version(best->version,v.version)<0)best=&v;
		}
		if(!best){err="no version of '"+name+"' satisfies '"+req+"'";return false;}
		int major=major_of(best->version);
		auto& by_major=resolved[name];
		auto existing=by_major.find(major);
		if(existing!=by_major.end()&&compare_version(existing->second.version,best->version)>=0)
			best=&existing->second;
		by_major[major]=*best;
		for(const auto& d:best->deps)queue.push_back({d.name,d.req});
	}
	for(const auto& by_name:resolved){
		for(const auto& by_major:by_name.second){
			const PackageVersion& pv=by_major.second;
			ResolvedPkg rp;
			rp.name=by_name.first;
			rp.version=pv.version;
			rp.sha256=pv.sha256;
			rp.mio_version=pv.mio_version;
			rp.url=pv.url;
			for(const auto& d:pv.deps)rp.deps.push_back(d.name);
			if(opt.enable_all){
				for(const auto& s:pv.subp)rp.subp.push_back(s.name);
			}else{
				for(const auto& enabled:opt.enable)
					for(const auto& s:pv.subp)if(s.name==enabled)rp.subp.push_back(enabled);
			}
			out.push_back(std::move(rp));
		}
	}
	return true;
}
static bool resolve_package_request(const string& raw_name,const string& version,const InstallOptions& opt,vector<ResolvedPkg>& out,string& err){
	string name=to_lower(trim(raw_name));
	if(name.empty()){err="empty package name";return false;}
	vector<Dependency> roots={{name,trim(version)}};
	return resolve_all(roots,opt,out,err);
}
static bool resolve_config_dependencies(const ProjectConfig& config,const InstallOptions& opt,vector<ResolvedPkg>& out,string& err){
	if(config.deps.empty()){
		out.clear();
		return true;
	}
	return resolve_all(config.deps,opt,out,err);
}
static bool lock_matches_config(const LockFile& lock,const ProjectConfig& config){
	if(lock.dependencies.size()!=config.deps.size())return false;
	vector<pair<string,string>> expected,actual;
	for(const auto& d:config.deps)expected.push_back({to_lower(trim(d.name)),trim(d.version)});
	for(const auto& d:lock.dependencies)actual.push_back({to_lower(trim(d.name)),trim(d.version)});
	std::sort(expected.begin(),expected.end());
	std::sort(actual.begin(),actual.end());
	if(expected!=actual)return false;
	if(lock.pkgs.empty()&&!config.deps.empty())return false;
	map<string,vector<string>> versions;
	for(const auto& p:lock.pkgs){
		if(p.name.empty()||p.version.empty()||p.url.empty())return false;
		versions[to_lower(p.name)].push_back(p.version);
	}
	for(const auto& d:config.deps){
		bool found=false;
		auto it=versions.find(to_lower(trim(d.name)));
		if(it!=versions.end())
			for(const auto& version:it->second)if(satisfies(version,d.version)){found=true;break;}
		if(!found)return false;
	}
	for(const auto& p:lock.pkgs){
		for(const auto& dep:p.deps)
			if(versions.find(to_lower(dep))==versions.end())return false;
	}
	return true;
}
static bool write_project_lock(const ProjectConfig& config,const vector<ResolvedPkg>& pkgs,string& err){
	LockFile lock;
	for(const auto& d:config.deps)lock.dependencies.push_back({to_lower(trim(d.name)),trim(d.version)});
	for(const auto& rp:pkgs){
		LockedPkg lp;
		lp.name=rp.name;lp.version=rp.version;lp.sha256=rp.sha256;
		lp.mio_version=rp.mio_version;lp.url=rp.url;lp.subp=rp.subp;lp.deps=rp.deps;
		lock.upsert(lp);
	}
	return write_lock(project_lock_path(),lock,err);
}
static bool resolve_project(const ProjectConfig& config,const InstallOptions& opt,vector<ResolvedPkg>& out,string& err){
	LockFile lock;
	if(file_exists(project_lock_path())){
		if(read_lock(project_lock_path(),lock,err)){
			if(lock_matches_config(lock,config)){
				out.clear();
				for(const auto& lp:lock.pkgs){
					ResolvedPkg rp;
					rp.name=lp.name;rp.version=lp.version;rp.sha256=lp.sha256;
					rp.mio_version=lp.mio_version;rp.url=lp.url;rp.subp=lp.subp;rp.deps=lp.deps;
					out.push_back(std::move(rp));
				}
				return true;
			}
		}else{
			fprintf(stderr,"warning: invalid %s; resolving dependencies again: %s\n",project_lock_path().c_str(),err.c_str());
			err.clear();
		}
	}
	if(!resolve_all(config.deps,opt,out,err))return false;
	return write_project_lock(config,out,err);
}
}

#endif
