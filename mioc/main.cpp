#define _CRT_SECURE_NO_WARNINGS
#define _CRT_NONSTDC_NO_DEPRECATE
#include<cstdio>
#include<cstdlib>
#include<cstring>
#include<string>
#include<vector>
#include<unordered_map>
#include<sys/stat.h>
using std::string;
#ifdef _WIN32
#define mio_stat _stat64
#define mio_stat_t struct _stat64
#else
#define mio_stat stat
#define mio_stat_t struct stat
#endif
#include"compiler.hpp"
static void help(const char* prog){
	fprintf(stderr,"Usage: %s <input...> [-o <output>] [-I <include_path>] [-D <macro>[=<value>]] [--extern <name>=<path>] [-S] [-c] [-O<0|1|2|3>] [--release]\n",prog);
	fprintf(stderr,"  Mio compiler - compiles Mio source to native code\n");
	fprintf(stderr,"  Input files can be: .mio (source),.ll (LLVM IR),.s (assembly),.o (object)\n");
	fprintf(stderr,"  -o <file>   specify output file (.ll/.s/.o/.exe or no extension)\n");
	fprintf(stderr,"  -S          emit assembly (.s) instead of executable\n");
	fprintf(stderr,"  -c          compile only,emit object file (.o) instead of executable\n");
	fprintf(stderr,"  -I <path>   add include path for .mio file resolution\n");
	fprintf(stderr,"  --extern <name>=<path>  map package name to its unpacked directory (for import [name] / [name.subp])\n");
	fprintf(stderr,"  -D <macro>  define a macro (e.g. -D DEBUG or -D VERSION=2)\n");
	fprintf(stderr,"  -O0         no optimization\n");
	fprintf(stderr,"  -O1         basic optimization\n");
	fprintf(stderr,"  -O2         standard optimization (default for --release)\n");
	fprintf(stderr,"  -O3         aggressive optimization\n");
	fprintf(stderr,"  --release   release mode (enables -O2 and caching)\n");
	fprintf(stderr,"  -l <lib>    link with library (e.g. -lstdmio -lm). default: -lstdmio -lm\n");
	fprintf(stderr,"  -static     link statically (no DLL dependencies)\n");
}
static bool file_exists(const string& path){
	mio_stat_t st;
	return mio_stat(path.c_str(),&st)==0;
}
static string getFileExtension(const string& path){
	size_t dot=path.find_last_of('.');
	return (dot!=string::npos)?path.substr(dot):"";
}
static bool isMioFile(const string& path){return getFileExtension(path)==".mio";}
static bool isLibFile(const string& path){
#ifdef _WIN32
	return getFileExtension(path)==".lib";
#else
	return getFileExtension(path)==".a";
#endif
}
static bool isLinkableFile(const string& path){
	return Compiler::isObjectFile(path)||Compiler::isLLVMFile(path)||Compiler::isAssemblyFile(path)||isLibFile(path);
}
int main(int argc,char* argv[]){
	try{
		if(argc<2){help(argv[0]);exit(0);}
		if(argc==2&&(strcmp(argv[1],"-v")==0||strcmp(argv[1],"--version")==0))
			printf("mio version 3.8.1\nCopyright (c) 2026 mioLanguage\nMIT License\n"),
			help(argv[0]),
			exit(0);
		else if(argc==2&&(strcmp(argv[1],"-h")==0||strcmp(argv[1],"--help")==0))
			help(argv[0]),exit(0);
		string output_file;
		std::vector<string> input_files,include_paths,link_libs;

		bool emit_asm=false,compile_only=false,static_link=false,release=false;
		int opt_level=0;
		std::unordered_map<string,int> macros;
		std::unordered_map<string,string> extern_modules;
		for(int i=1;i<argc;i++){
			if(strcmp(argv[i],"-o")==0&&i+1<argc)output_file=argv[++i];
			else if(strcmp(argv[i],"-I")==0&&i+1<argc)include_paths.push_back(argv[++i]);
			else if(strcmp(argv[i],"--extern")==0&&i+1<argc){
				string arg=argv[++i];
				size_t eq=arg.find('=');
				if(eq==string::npos){fprintf(stderr,"error: --extern requires name=path\n");exit(1);}
				extern_modules[arg.substr(0,eq)]=arg.substr(eq+1);
			}
			else if(strncmp(argv[i],"--extern=",9)==0){
				string arg=argv[i]+9;
				size_t eq=arg.find('=');
				if(eq==string::npos){fprintf(stderr,"error: --extern requires name=path\n");exit(1);}
				extern_modules[arg.substr(0,eq)]=arg.substr(eq+1);
			}
			else if(strcmp(argv[i],"-D")==0&&i+1<argc){
				string define=argv[++i];
				size_t eq=define.find('=');
				if(eq!=string::npos)macros[define.substr(0,eq)]=atoi(define.substr(eq+1).c_str());
				else macros[define]=1;
			}
			else if(strcmp(argv[i],"-S")==0)emit_asm=true;
			else if(strcmp(argv[i],"-c")==0)compile_only=true;
			else if(strcmp(argv[i],"-static")==0)static_link=true;
			else if(strcmp(argv[i],"-l")==0&&i+1<argc)link_libs.push_back(argv[++i]);
			else if(strncmp(argv[i],"-l",2)==0&&strlen(argv[i])>2)link_libs.push_back(argv[i]+2);
			else if(strcmp(argv[i],"--release")==0){release=true;opt_level=2;}
			else if(strncmp(argv[i],"-O",2)==0&&strlen(argv[i])==3&&argv[i][2]>='0'&&argv[i][2]<='3')opt_level=argv[i][2]-'0';
			else input_files.push_back(argv[i]);
		}
		if(input_files.empty()){help(argv[0]);exit(1);}

#ifdef _WIN32
		link_libs.push_back("windows/kernel32.lib");
		link_libs.push_back("windows/legacy_stdio_definitions.lib");
		link_libs.push_back("windows/legacy_stdio_wide_specifiers.lib");
		if(static_link)link_libs.push_back("windows/libcmt.lib");
		link_libs.push_back("windows/libvcruntime.lib");
		link_libs.push_back("windows/msvcrt.lib");
		link_libs.push_back("windows/ntdll.lib");
		link_libs.push_back("windows/ucrt.lib");
#endif
		macros["__MIO__"]=1;
		macros["__MIO_VERSION__"]=308;
#ifdef _WIN32
		macros["_WIN32"]=1;
		macros["_WIN64"]=(sizeof(void*)>=8)?1:0;
#elif defined(__linux__)
		macros["__linux__"]=1;
		macros["__LP64__"]=(sizeof(void*)>=8)?1:0;
#elif defined(__APPLE__)
		macros["__APPLE__"]=1;
		macros["__LP64__"]=(sizeof(void*)>=8)?1:0;
#endif
#if defined(__x86_64__)||defined(__x86_64)||defined(__amd64__)||defined(__amd64)||defined(_M_AMD64)||defined(_M_X64)
		macros["__x86_64__"]=1;
#elif defined(__i386__)||defined(__i386)||defined(__i686__)||defined(__i686)||defined(_M_IX86)||defined(_X86_)
		macros["__x86__"]=1;
#elif defined(__aarch64__)||defined(__arm64__)||defined(_M_ARM64)
		macros["__aarch64__"]=1;
		macros["__arm64__"]=1;
#elif defined(__arm__)||defined(__arm)||defined(__thumb__)||defined(_M_ARM)
		macros["__arm__"]=1;
#endif
		if(release) macros["__MIO_RELEASE__"]=1;
		else macros["__MIO_DEBUG__"]=1;
		link_libs.push_back("compiler_rt.builtins");
		string compiler_dir;
		{
			const char* ls=nullptr;
			for(const char* p=argv[0];*p;p++)
				if(*p=='/'||*p=='\\')ls=p;
			if(ls)compiler_dir=string(argv[0],ls-argv[0]);
		}
		std::vector<string> resolved_libs;
		for(const auto& lib:link_libs){
			bool found=false;
			auto tryPath=[&](const string& base,const string& suffix=""){
				if(found)return;
				string path=base+suffix;
				if(file_exists(path)){resolved_libs.push_back(path);found=true;}
			};
#ifdef _WIN32
			bool hasExt=(lib.size()>4&&(lib.substr(lib.size()-4)==".lib"||lib.substr(lib.size()-4)==".Lib"));
			string ext=hasExt?"":".lib";
			tryPath(compiler_dir+"/lib/"+lib,ext);
			tryPath(compiler_dir+"/../lib/"+lib,ext);
			tryPath(compiler_dir+"/lib/windows/"+lib,ext);
			tryPath(compiler_dir+"/../lib/windows/"+lib,ext);
			if(!found)resolved_libs.push_back(lib);
#else
			bool hasExt=(lib.size()>2&&lib.substr(lib.size()-2)==".a");
			string ext=hasExt?"":".a";
			tryPath(compiler_dir+"/lib/lib"+lib,ext);
			tryPath(compiler_dir+"/../lib/lib"+lib,ext);
			if(!found&&lib=="compiler_rt.builtins")
				tryPath(compiler_dir+"/../lib/"+lib,ext);
			if(!found)resolved_libs.push_back(lib);
#endif
		}
		string bundled_lib_path=compiler_dir+"/lib/windows";
		if(!file_exists(bundled_lib_path+"/.")){
			bundled_lib_path=compiler_dir+"/../lib/windows";
		}
		if(!compiler_dir.empty()){
			string inc=compiler_dir+"/include";
			if(file_exists(inc+"/std.mio")){
				include_paths.push_back(inc);
			}else{
				inc=compiler_dir+"/../include";
				if(file_exists(inc+"/std.mio")){
					include_paths.push_back(inc);
				}
			}
		}
		if(input_files.size()==1){
			const auto& input_file=input_files[0];
			string ext=getFileExtension(input_file);
			if(isMioFile(input_file)){
				Compiler cg;
				string output;
				if(!output_file.empty()){
					output=output_file;
				}else if(emit_asm){
					output=input_file.substr(0,input_file.size()-ext.size())+".s";
				}else if(compile_only){
					output=input_file.substr(0,input_file.size()-ext.size())+".o";
				}else{
					output=input_file.substr(0,input_file.size()-ext.size())+".exe";
				}
				bool ok=cg.compiling(input_file,output,include_paths,macros,resolved_libs,bundled_lib_path,emit_asm,compile_only,static_link,release,opt_level,extern_modules);
				if(!ok)exit(1);
			}else if(isLinkableFile(input_file)){
				string exe_path=output_file.empty()?(input_file.substr(0,input_file.size()-ext.size())+".exe"):output_file;
				Compiler cg;
				std::vector<string> files={input_file};
				bool ok=cg.linkExecutableFiles(files,exe_path,static_link,resolved_libs,bundled_lib_path);
				if(!ok)exit(1);
			}else{
				fprintf(stderr,"error: unknown file type '%s'\n",input_file.c_str());
				exit(1);
			}
		}else{
			std::vector<string> link_files;
			for(const auto& input_file:input_files){
				string ext=getFileExtension(input_file);
				if(isMioFile(input_file)){
					Compiler cg;
					string obj_path=input_file.substr(0,input_file.size()-ext.size())+".o";
					bool ok=cg.compiling(input_file,obj_path,include_paths,macros,resolved_libs,bundled_lib_path,false,true,static_link,release,opt_level,extern_modules);
					if(!ok)exit(1);
					link_files.push_back(obj_path);
				}else if(isLinkableFile(input_file)){
					link_files.push_back(input_file);
				}else{
					fprintf(stderr,"error: unknown file type '%s'\n",input_file.c_str());
					exit(1);
				}
			}
			string exe_path=output_file.empty()?"a"+string(".exe"):output_file;
			Compiler cg;
			bool ok=cg.linkExecutableFiles(link_files,exe_path,static_link,resolved_libs,bundled_lib_path);
			if(!ok)exit(1);
			fprintf(stdout,"Generated: %s\n",exe_path.c_str());
		}
	}catch(const std::exception& e){
		fprintf(stderr,"fatal error: %s\n",e.what());
		exit(1);
	}catch(...){
		fprintf(stderr,"fatal: unknown error (exception not derived from std::exception)\n");
		exit(1);
	}
	return 0;
}