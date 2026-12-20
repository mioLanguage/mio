#ifndef CARICO_BINARIES_HPP
#define CARICO_BINARIES_HPP
#include"install.hpp"
#include"build.hpp"
#include<set>
#include<chrono>

namespace carico{
struct PackageBinary{
	string name;
	string package;
	string version;
	string source;
	string output;
};
struct StagedBinary{
	PackageBinary binary;
	string temporary;
};
static string normalize_binary_name(const string& name){
	string normalized=to_lower(name);
	if(normalized.empty()||normalized=="."||normalized=="..")return "";
	for(char c:normalized)
		if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'))return "";
	return normalized;
}
static bool read_binary_owners(BinaryOwners& owners,string& err){
	owners.clear();
	string content=read_file(carico_packages_json_path());
	if(content.empty())return true;
	json root;
	try{root=json::parse(content);}catch(const std::exception& e){
		err="failed to parse "+carico_packages_json_path()+": "+e.what();
		return false;
	}
	if(!root.is_object()||!root.contains("binaries"))return true;
	if(!root["binaries"].is_object()){
		err="invalid binaries index in "+carico_packages_json_path();
		return false;
	}
	for(auto it=root["binaries"].begin();it!=root["binaries"].end();++it){
		if(!it.value().is_object())continue;
		string package=it.value().value("package","");
		string version=it.value().value("version","");
		if(!package.empty()&&!version.empty())
			owners[it.key()]={package,version};
	}
	return true;
}
static bool collect_package_binaries(const vector<ResolvedPkg>& pkgs,vector<PackageBinary>& binaries,string& err){
	binaries.clear();
	for(const auto& pkg:pkgs){
		string package_dir=join_path(carico_pkgs_dir(),pkg.name+"-"+pkg.version);
		ProjectConfig config;
		if(!read_config(join_path(package_dir,"carico.toml"),config,err))return false;
		std::set<string> declared;
		for(const auto& target:config.bins){
			string name=normalize_binary_name(target.name);
			if(name.empty()){
				err="invalid binary name '"+target.name+"' in package '"+pkg.name+"'";
				return false;
			}
			if(!declared.insert(name).second){
				err="duplicate binary '"+name+"' in package '"+pkg.name+"'";
				return false;
			}
			if(target.path.find('\\')!=string::npos||target.path.find(':')!=string::npos){
				err="binary path must be relative to package root: "+target.path;
				return false;
			}
			fs::path relative(target.path);
			if(relative.empty()||relative.is_absolute()){
				err="binary path must be relative to package root: "+target.path;
				return false;
			}
			for(const auto& part:relative)
				if(part==".."){
					err="binary path cannot escape package root: "+target.path;
					return false;
				}
			string source=join_path(package_dir,target.path);
			if(!fs::is_regular_file(source)){
				err="binary source not found for '"+name+"': "+source;
				return false;
			}
			string output=join_path(carico_bin_dir(),name);
#ifdef _WIN32
			output+=".exe";
#endif
			binaries.push_back({name,pkg.name,pkg.version,source,output});
		}
	}
	return true;
}
static bool compile_package_binaries(const vector<ResolvedPkg>& pkgs,bool force,const string& argv0,BinaryOwners& owners,string& err){
	vector<PackageBinary> candidates;
	if(!collect_package_binaries(pkgs,candidates,err))return false;
	if(!read_binary_owners(owners,err))return false;
	map<string,PackageBinary> selected;
	for(const auto& candidate:candidates){
		auto existing=selected.find(candidate.name);
		if(existing!=selected.end()&&!force){
			err="binary command '"+candidate.name+"' is provided by multiple packages";
			return false;
		}
		selected[candidate.name]=candidate;
	}
	vector<StagedBinary> staged;
	string mioc=mioc_path(argv0);
	for(const auto& item:selected){
		const PackageBinary& binary=item.second;
		auto owner=owners.find(binary.name);
		bool same_owner=owner!=owners.end()&&owner->second.first==binary.package&&owner->second.second==binary.version;
		bool output_exists=fs::exists(binary.output);
		if(!force){
			if(owner!=owners.end()&&!same_owner){
				err="binary command '"+binary.name+"' is already provided by package '"+owner->second.first+"'; use --force to override";
				return false;
			}
			if(output_exists&&!same_owner){
				err="binary command path already exists: "+binary.output+"; use --force to override";
				return false;
			}
		}
		if(same_owner&&output_exists&&!force)continue;
		owners[binary.name]={binary.package,binary.version};
		string temporary;
		auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
		for(unsigned int suffix=0;;suffix++){
			temporary=binary.output+".carico-tmp-"+std::to_string(stamp)+"-"+std::to_string(suffix);
#ifdef _WIN32
			temporary+=".exe";
#endif
			if(!fs::exists(temporary))break;
		}
		staged.push_back({binary,temporary});
	}
	if(!staged.empty()&&!make_dirs(carico_bin_dir())){
		err="cannot create binary directory: "+carico_bin_dir();
		return false;
	}
	for(const auto& stage:staged){
		string cmdline=shell_quote(mioc)+" "+shell_quote(stage.binary.source)+" -o "+shell_quote(stage.temporary);
		for(const auto& pkg:pkgs){
			string package_dir=join_path(carico_pkgs_dir(),pkg.name+"-"+pkg.version);
			cmdline+=" --extern "+shell_quote(pkg.name+"="+package_dir);
		}
		printf("+ %s\n",cmdline.c_str());
		int rc=std::system(cmdline.c_str());
		if(rc!=0){
			for(const auto& cleanup:staged)if(fs::exists(cleanup.temporary))fs::remove(cleanup.temporary);
			err="mioc failed to compile binary '"+stage.binary.name+"' (exit code "+std::to_string(rc)+")";
			return false;
		}
	}
	for(const auto& stage:staged){
		std::error_code ec;
		if(fs::exists(stage.binary.output)){
			if(!force){
				for(const auto& cleanup:staged)if(fs::exists(cleanup.temporary))fs::remove(cleanup.temporary);
				err="binary command path already exists: "+stage.binary.output+"; use --force to override";
				return false;
			}
			fs::remove(stage.binary.output,ec);
			if(ec){
				for(const auto& cleanup:staged)if(fs::exists(cleanup.temporary))fs::remove(cleanup.temporary);
				err="cannot replace binary '"+stage.binary.name+"': "+ec.message();
				return false;
			}
		}
		fs::rename(stage.temporary,stage.binary.output,ec);
		if(ec){
			for(const auto& cleanup:staged)if(fs::exists(cleanup.temporary))fs::remove(cleanup.temporary);
			err="cannot install binary '"+stage.binary.name+"': "+ec.message();
			return false;
		}
		printf("installed command %s\n",stage.binary.name.c_str());
	}
	return true;
}
static bool install_resolved(const vector<ResolvedPkg>& pkgs,const InstallOptions& opt,const string& argv0,string& err){
	for(const auto& pkg:pkgs)
		if(!install_package(pkg,err))return false;
	BinaryOwners owners;
	if(!compile_package_binaries(pkgs,opt.force,argv0,owners,err))return false;
	return write_packages_index(pkgs,owners,err);
}
}

#endif
