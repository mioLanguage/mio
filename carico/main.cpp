#include"util.hpp"
#include"http.hpp"
#include"zip.hpp"
#include"registry.hpp"
#include"config.hpp"
#include"lock.hpp"
#include"install.hpp"
#include"build.hpp"
#include"binaries.hpp"
#include<curl/curl.h>

using namespace carico;

static void print_help(const char* prog){
	printf("carico - package manager for Mio\n");
	printf("usage: %s <command> [args]\n\n",prog);
	printf("commands:\n");
	printf("  add <name>[@version] [--force]  add a dependency and install it\n");
	printf("  install [name[@ver]] [--enable sub]... [--enableall] [--force]\n");
	printf("                         install a package standalone, or project deps\n");
	printf("  fetch                  alias of install\n");
	printf("  remove <name>          remove a dependency from carico.toml\n");
	printf("  rm                     alias of remove\n");
	printf("  build [--force] [mioc args] resolve lock, install deps and build (requires carico.toml)\n");
	printf("  run [--force] [mioc args]   resolve lock, install deps, build and run (requires carico.toml)\n");
	printf("  mirror [url]           show or set registry mirror\n");
	printf("  setup                  configure Carico's command PATH\n");
	printf("  -V, --version          show version\n");
}

static void parse_name_version(const string& arg,string& name,string& version){
	size_t at=arg.find('@');
	if(at==string::npos){name=arg;version="";}
	else{name=arg.substr(0,at);version=arg.substr(at+1);}
}

#ifdef _WIN32
static std::wstring expand_windows_environment(const std::wstring& value){
	DWORD size=ExpandEnvironmentStringsW(value.c_str(),nullptr,0);
	if(!size)return value;
	std::vector<wchar_t> buffer(size);
	DWORD written=ExpandEnvironmentStringsW(value.c_str(),buffer.data(),size);
	if(!written||written>size)return value;
	return std::wstring(buffer.data());
}

static std::wstring normalize_windows_path(std::wstring value){
	while(!value.empty()&&(value.front()==L' '||value.front()==L'\t'))value.erase(value.begin());
	while(!value.empty()&&(value.back()==L' '||value.back()==L'\t'))value.pop_back();
	if(value.size()>=2&&value.front()==L'"'&&value.back()==L'"')
		value=value.substr(1,value.size()-2);
	std::replace(value.begin(),value.end(),L'/',L'\\');
	while(value.size()>3&&value.back()==L'\\')value.pop_back();
	return value;
}

static bool same_windows_path(const std::wstring& left,const std::wstring& right){
	std::wstring expanded_left=normalize_windows_path(expand_windows_environment(left));
	std::wstring expanded_right=normalize_windows_path(expand_windows_environment(right));
	return !expanded_left.empty()&&!expanded_right.empty()&&
		CompareStringOrdinal(expanded_left.c_str(),static_cast<int>(expanded_left.size()),
			expanded_right.c_str(),static_cast<int>(expanded_right.size()),TRUE)==CSTR_EQUAL;
}

static bool windows_user_bin_dir(std::wstring& path){
	DWORD size=GetEnvironmentVariableW(L"USERPROFILE",nullptr,0);
	const wchar_t* variable=L"USERPROFILE";
	if(!size){
		size=GetEnvironmentVariableW(L"HOME",nullptr,0);
		variable=L"HOME";
	}
	if(!size)return false;
	std::vector<wchar_t> buffer(size);
	DWORD written=GetEnvironmentVariableW(variable,buffer.data(),size);
	if(!written||written>=size)return false;
	path.assign(buffer.data(),written);
	if(!path.empty()&&path.back()!=L'\\'&&path.back()!=L'/')path.push_back(L'\\');
	path+=L".carico\\bin";
	return true;
}

static int setup_windows_path(){
	std::wstring bin_dir;
	if(!windows_user_bin_dir(bin_dir)){
		fprintf(stderr,"error: USERPROFILE and HOME are not set\n");
		return 1;
	}
	HKEY key=nullptr;
	LONG status=RegCreateKeyExW(HKEY_CURRENT_USER,L"Environment",0,nullptr,0,
		KEY_QUERY_VALUE|KEY_SET_VALUE,nullptr,&key,nullptr);
	if(status!=ERROR_SUCCESS){
		fprintf(stderr,"error: cannot open current user's environment registry key (code %ld)\n",static_cast<long>(status));
		return 1;
	}
	DWORD type=REG_EXPAND_SZ;
	DWORD size=0;
	status=RegQueryValueExW(key,L"Path",nullptr,&type,nullptr,&size);
	std::wstring current_path;
	if(status==ERROR_SUCCESS){
		if(type!=REG_SZ&&type!=REG_EXPAND_SZ){
			RegCloseKey(key);
			fprintf(stderr,"error: current user's PATH has an unsupported registry type\n");
			return 1;
		}
		std::vector<wchar_t> buffer(size/sizeof(wchar_t)+1,L'\0');
		status=RegQueryValueExW(key,L"Path",nullptr,&type,
			reinterpret_cast<LPBYTE>(buffer.data()),&size);
		if(status!=ERROR_SUCCESS){
			RegCloseKey(key);
			fprintf(stderr,"error: cannot read current user's PATH (code %ld)\n",static_cast<long>(status));
			return 1;
		}
		current_path.assign(buffer.data());
	}else if(status!=ERROR_FILE_NOT_FOUND){
		RegCloseKey(key);
		fprintf(stderr,"error: cannot read current user's PATH (code %ld)\n",static_cast<long>(status));
		return 1;
	}
	size_t start=0;
	while(start<=current_path.size()){
		size_t end=current_path.find(L';',start);
		if(end==std::wstring::npos)end=current_path.size();
		if(same_windows_path(current_path.substr(start,end-start),bin_dir)){
			RegCloseKey(key);
			printf("Carico's command directory is already in the current user's PATH\n");
			return 0;
		}
		if(end==current_path.size())break;
		start=end+1;
	}
	if(!current_path.empty())current_path.push_back(L';');
	current_path+=bin_dir;
	status=RegSetValueExW(key,L"Path",0,type,
		reinterpret_cast<const BYTE*>(current_path.c_str()),
		static_cast<DWORD>((current_path.size()+1)*sizeof(wchar_t)));
	RegCloseKey(key);
	if(status!=ERROR_SUCCESS){
		fprintf(stderr,"error: cannot update current user's PATH (code %ld)\n",static_cast<long>(status));
		return 1;
	}
	DWORD_PTR result=0;
	if(!SendMessageTimeoutW(HWND_BROADCAST,WM_SETTINGCHANGE,0,
		reinterpret_cast<LPARAM>(L"Environment"),SMTO_ABORTIFHUNG,5000,&result))
		printf("warning: PATH was saved, but Windows could not notify running applications\n");
	printf("Added Carico's command directory to the current user's PATH\n");
	printf("Open a new terminal to use installed commands.\n");
	return 0;
}
#else
static int setup_unix_path(){
	const char* home=getenv("HOME");
	if(!home||!*home){
		fprintf(stderr,"error: HOME is not set\n");
		return 1;
	}
	const char* shell_env=getenv("SHELL");
	string shell=shell_env&&*shell_env?fs::path(shell_env).filename().string():"";
	string config_path;
	string path_line;
	if(shell=="bash"){
		config_path=join_path(home,".bashrc");
		path_line="export PATH=\"$HOME/.carico/bin:$PATH\"";
	}else if(shell=="zsh"){
		config_path=join_path(home,".zshrc");
		path_line="export PATH=\"$HOME/.carico/bin:$PATH\"";
	}else if(shell=="fish"){
		config_path=join_path(home,".config/fish/config.fish");
		path_line="fish_add_path \"$HOME/.carico/bin\"";
	}else{
		config_path=join_path(home,".profile");
		path_line="export PATH=\"$HOME/.carico/bin:$PATH\"";
	}
	string bin_dir=join_path(home,".carico/bin");
	if(!make_dirs(bin_dir)){
		fprintf(stderr,"error: cannot create command directory: %s\n",bin_dir.c_str());
		return 1;
	}
	string parent=fs::path(config_path).parent_path().string();
	if(!make_dirs(parent)){
		fprintf(stderr,"error: cannot create shell configuration directory: %s\n",parent.c_str());
		return 1;
	}
	string contents;
	if(fs::exists(config_path)){
		std::ifstream in(config_path,std::ios::binary);
		if(!in){
			fprintf(stderr,"error: cannot read shell configuration: %s\n",config_path.c_str());
			return 1;
		}
		std::ostringstream buffer;
		buffer<<in.rdbuf();
		if(in.bad()){
			fprintf(stderr,"error: failed reading shell configuration: %s\n",config_path.c_str());
			return 1;
		}
		contents=buffer.str();
		std::istringstream lines(contents);
		string existing_line;
		while(std::getline(lines,existing_line)){
			if(trim(existing_line)==path_line){
				printf("Carico's command directory is already configured in %s\n",config_path.c_str());
				return 0;
			}
		}
	}
	std::ofstream out(config_path,std::ios::binary|std::ios::app);
	if(!out){
		fprintf(stderr,"error: cannot update shell configuration: %s\n",config_path.c_str());
		return 1;
	}
	if(!contents.empty()&&contents.back()!='\n')out<<'\n';
	out<<path_line<<'\n';
	if(!out){
		fprintf(stderr,"error: failed writing shell configuration: %s\n",config_path.c_str());
		return 1;
	}
	printf("Added Carico's command directory to %s\n",config_path.c_str());
	printf("Open a new terminal or reload your shell configuration to use installed commands.\n");
	return 0;
}
#endif

static int setup_path(){
#ifdef _WIN32
	return setup_windows_path();
#else
	return setup_unix_path();
#endif
}

int main(int argc,char** argv){
	if(argc<2){print_help(argv[0]);return 0;}
	string cmd=argv[1];
	if(cmd=="-V"||cmd=="--version"){printf("carico 0.1.0\n");return 0;}
	if(cmd=="help"||cmd=="-h"||cmd=="--help"){print_help(argv[0]);return 0;}
	if(cmd=="setup"){
		if(argc!=2){
			fprintf(stderr,"error: 'setup' does not accept arguments\n");
			return 1;
		}
		return setup_path();
	}
	curl_global_init(CURL_GLOBAL_DEFAULT);
	int rc=0;
	if(cmd=="add"){
		if(argc<3){printf("error: 'add' requires a package name\n");rc=1;}
		else{
			InstallOptions opt;
			string package_arg;
			bool arg_err=false;
			for(int i=2;i<argc;i++){
				string arg=argv[i];
				if(arg=="--force")opt.force=true;
				else if(!arg.empty()&&arg[0]=='-')arg_err=true;
				else if(package_arg.empty())package_arg=arg;
				else arg_err=true;
			}
			string err;
			if(arg_err||package_arg.empty()){
				printf("error: invalid arguments for 'add'\n");rc=1;
			}else{
				string name,version;
				parse_name_version(package_arg,name,version);
				vector<ResolvedPkg> pkgs;
				string normalized_name=to_lower(trim(name));
				if(!resolve_package_request(normalized_name,version,opt,pkgs,err)){
					printf("error: %s\n",err.c_str());rc=1;
				}else{
					string resolved_version;
					for(const auto& pkg:pkgs)if(pkg.name==normalized_name)resolved_version=pkg.version;
					if(resolved_version.empty()){
						printf("error: failed to resolve '%s'\n",normalized_name.c_str());rc=1;
					}else if(!install_resolved(pkgs,opt,argv[0],err)||
						!add_dependency_to_config("carico.toml",normalized_name,resolved_version,err)){
						printf("error: %s\n",err.c_str());rc=1;
					}else printf("added %s %s\n",normalized_name.c_str(),resolved_version.c_str());
				}
			}
		}
	}else if(cmd=="install"||cmd=="fetch"){
		InstallOptions opt;
		string name,version;
		bool has_name=false,arg_err=false;
		for(int i=2;i<argc;i++){
			string a=argv[i];
			if(a=="--enableall")opt.enable_all=true;
			else if(a=="--force")opt.force=true;
			else if(a=="--enable"){if(i+1<argc)opt.enable.push_back(argv[++i]);else arg_err=true;}
			else if(!a.empty()&&a[0]=='-'){printf("error: unknown option '%s'\n",a.c_str());arg_err=true;}
			else if(!has_name){has_name=true;parse_name_version(a,name,version);}
			else arg_err=true;
		}
		if(arg_err){printf("error: invalid arguments\n");rc=1;}
		else{
			string err;
			if(has_name){
				vector<ResolvedPkg> pkgs;
				if(!resolve_package_request(name,version,opt,pkgs,err)||!install_resolved(pkgs,opt,argv[0],err)){
					printf("error: %s\n",err.c_str());rc=1;
				}
			}else{
				ProjectConfig cfg;
				vector<ResolvedPkg> pkgs;
				if(!read_config("carico.toml",cfg,err)||
					!resolve_config_dependencies(cfg,opt,pkgs,err)||
					!install_resolved(pkgs,opt,argv[0],err)){
					printf("error: %s\n",err.c_str());rc=1;
				}else if(cfg.deps.empty())printf("no dependencies to install\n");
			}
		}
	}else if(cmd=="remove"||cmd=="rm"){
		if(argc<3){printf("error: 'remove' requires a package name\n");rc=1;}
		else{
			string err;
			if(!remove_dependency_from_config("carico.toml",to_lower(trim(argv[2])),err)){printf("error: %s\n",err.c_str());rc=1;}
		}
	}else if(cmd=="build"||cmd=="run"){
		vector<string> mioc_args;
		InstallOptions opt;
		for(int i=2;i<argc;i++){
			string arg=argv[i];
			if(arg=="--force")opt.force=true;
			else mioc_args.push_back(arg);
		}
		if(mioc_args.empty()){printf("error: '%s' requires input files\n",cmd.c_str());rc=1;}
		else{
			string err;
			vector<ResolvedPkg> pkgs;
			ProjectConfig cfg;
			if(!file_exists("carico.toml")){
				printf("error: carico.toml not found; build and run require a project\n");
				rc=1;
			}else if(!read_config("carico.toml",cfg,err)){
				printf("error: %s\n",err.c_str());
				rc=1;
			}else if(!resolve_project(cfg,opt,pkgs,err)||!install_resolved(pkgs,opt,argv[0],err)){
				printf("error: %s\n",err.c_str());
				rc=1;
			}else{
				int sub=carico_build_or_run(cmd,mioc_args,argv[0],err);
				if(sub!=0){if(!err.empty())printf("error: %s\n",err.c_str());rc=sub;}
			}
		}
	}else if(cmd=="mirror"){
		if(argc<3){
			printf("registry: %s\n",registry_base_url().c_str());
		}else{
			string err;
			if(!set_registry_url(argv[2],err)){printf("error: %s\n",err.c_str());rc=1;}
			else printf("registry set to %s\n",registry_base_url().c_str());
		}
	}else{
		printf("error: unknown command '%s'\n",cmd.c_str());
		print_help(argv[0]);
		rc=1;
	}
	curl_global_cleanup();
	return rc;
}