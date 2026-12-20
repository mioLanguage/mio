#ifndef CARICO_INSTALL_HPP
#define CARICO_INSTALL_HPP
#include"util.hpp"
#include"http.hpp"
#include"zip.hpp"
#include"sha256.hpp"
#include"registry.hpp"
#include"resolver.hpp"
#include<cstdlib>
#include<map>

namespace carico{
// ===== 下载解压 =====
static bool install_package(const ResolvedPkg& rp,string& err){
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
		printf("already installed %s %s\n",rp.name.c_str(),rp.version.c_str());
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
// 更新 packages.json，同时保留已登记且仍安装着的其它包。
using BinaryOwners=map<string,pair<string,string>>;
static bool write_packages_index(const vector<ResolvedPkg>& pkgs,const BinaryOwners& binaries,string& err){
	map<pair<string,string>,json> entries;
	string current=read_file(carico_packages_json_path());
	if(!current.empty()){
		json root;
		try{root=json::parse(current);}catch(const std::exception& e){
			err="failed to parse "+carico_packages_json_path()+": "+e.what();
			return false;
		}
		if(root.contains("packages")&&root["packages"].is_array()){
			for(const auto& pkg:root["packages"]){
				if(!pkg.is_object())continue;
				string name=pkg.value("name","");
				string version=pkg.value("version","");
				if(name.empty()||version.empty())continue;
				string path=join_path(carico_pkgs_dir(),name+"-"+version);
				if(is_dir(path))entries[{name,version}]=pkg;
			}
		}
	}
	json arr=json::array();
	for(const auto& p:pkgs){
		string pdir=join_path(carico_pkgs_dir(),p.name+"-"+p.version);
		if(!is_dir(pdir)){err="installed package directory not found: "+pdir;return false;}
		json pkg=json::object();
		pkg["name"]=p.name;
		pkg["version"]=p.version;
		pkg["path"]=pdir;
		json subs=json::array();
		for(const auto& s:p.subp)subs.push_back(s);
		if(!subs.empty())pkg["subp"]=subs;
		entries[{p.name,p.version}]=std::move(pkg);
	}
	for(const auto& entry:entries)arr.push_back(entry.second);
	json root=json::object();
	root["packages"]=arr;
	json bin_index=json::object();
	for(const auto& binary:binaries){
		json owner=json::object();
		owner["package"]=binary.second.first;
		owner["version"]=binary.second.second;
		bin_index[binary.first]=std::move(owner);
	}
	root["binaries"]=std::move(bin_index);
	if(!make_dirs(carico_cache_dir())){err="cannot create cache dir";return false;}
	if(!write_file(carico_packages_json_path(),root.dump())){
		err="cannot write "+carico_packages_json_path();
		return false;
	}
	return true;
}
}

#endif