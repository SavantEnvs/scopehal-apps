// libFuzzer harness for the libscopehal / libscopeprotocols file readers.
//
// The fuzz input is written to a scratch file and handed to the reader through its public,
// file-name based API — exactly what ngscopeclient does when a user opens a capture/model file:
//   - *ImportFilter (FUZZ_FILTER=<class>): create the filter and set its file-name parameter; the
//     parameter's signal_changed() runs OnFileNameChanged(), which parses the whole file.
//   - FUZZ_TOUCHSTONE_PARSER: TouchstoneParser::Load(path, SParameters&)
//   - FUZZ_IBIS:     IBISParser::Load(path)
//   - FUZZ_EYEMASK:  EyeMask::Load(path)
// Kept across inputs on purpose: only the scratch path name. Each input creates and destroys its own
// filter/parser object, so one input's result depends only on that input.
#include "scopehal.h"
#include "scopeprotocols.h"
#include "IBISParser.h"
#include "TouchstoneParser.h"
#include "EyeMask.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <sys/stat.h>

#ifndef FUZZ_EXT
#define FUZZ_EXT ".bin"
#endif

static std::string g_path;

static std::string WriteInput(const uint8_t* data, size_t size)
{
	if(g_path.empty())
	{
		const char* t = getenv("TMPDIR");
		g_path = std::string((t && *t) ? t : "/tmp") + "/scopehal_fuzz_" + std::to_string(getpid()) + FUZZ_EXT;
	}
	FILE* fp = fopen(g_path.c_str(), "wb");
	if(!fp)
		abort();
	if(size && fwrite(data, 1, size, fp) != size)
		abort();
	fclose(fp);
	return g_path;
}

// Same start-up as upstream's tests/Filters/main.cpp: a headless Vulkan device (lavapipe in the image),
// then the transport/driver/filter registries. Waveform sample buffers (AcceleratorBuffer) need the
// device, so without it every import dereferences a null vk::raii::Device.
extern "C" int LLVMFuzzerInitialize(int*, char***)
{
	// scopehal's PipelineCacheManager creates and rewrites ~/.cache/ngscopeclient (and Mesa its shader
	// cache) on every start and exit. Under Mayhem $HOME may be read-only, missing for the running uid,
	// or shared by many concurrent processes, so give each process its own scratch $HOME and turn the
	// Mesa disk cache off: start-up then never depends on state left by another run.
	{
		const char* t = getenv("TMPDIR");
		std::string home = std::string((t && *t) ? t : "/tmp") + "/scopehal_fuzz_home_" + std::to_string(getpid());
		mkdir(home.c_str(), 0700);
		setenv("HOME", home.c_str(), 1);
		setenv("XDG_CACHE_HOME", (home + "/.cache").c_str(), 1);
		setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
	}
	if(!VulkanInit(true))
		abort();
	TransportStaticInit();
	DriverStaticInit();
	ScopeProtocolStaticInit();
	// Compiled compute shaders (e.g. TRCImportFilter's Convert8BitSamplesQuad.spv) are looked up as
	// "shaders/<name>.spv" under g_searchPaths. upstream's tests/Filters/main.cpp adds its own search path
	// for the same reason; build.sh leaves them in the CMake build dirs beside this binary.
	g_searchPaths.push_back(GetDirOfCurrentExecutable() + "/scopehal");
	g_searchPaths.push_back(GetDirOfCurrentExecutable() + "/scopeprotocols");
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	auto path = WriteInput(data, size);

#if defined(FUZZ_FILTER)
	auto f = new FUZZ_FILTER("#ffffff");
	f->AddRef();
	for(auto it = f->GetParamBegin(); it != f->GetParamEnd(); it++)
	{
		if(it->second.GetType() == FilterParameter::TYPE_FILENAME)
		{
			it->second.SetFileName(path);
			break;
		}
	}
	f->Release();
#elif defined(FUZZ_TOUCHSTONE_PARSER)
	TouchstoneParser p;
	SParameters params;
	p.Load(path, params);
#elif defined(FUZZ_IBIS)
	IBISParser p;
	p.Load(path);
#elif defined(FUZZ_EYEMASK)
	// EyeMask::Load() reports malformed YAML by letting yaml-cpp's exceptions propagate (its caller in
	// ngscopeclient catches them), so a YAML::Exception is a rejected input, not a crash.
	// Known upstream bug, filtered so the target can fuzz past it: EyeMask::Load(path) indexes
	// docs[0] without checking that the file holds any YAML document, so an empty (or
	// comment-only) file is an immediate out-of-bounds reference on the first input libFuzzer runs.
	try
	{
		if(YAML::LoadAll(std::string(reinterpret_cast<const char*>(data), size)).empty())
			return -1;
	}
	catch(const YAML::Exception&)
	{
		return -1;
	}
	try
	{
		EyeMask m;
		m.Load(path);
	}
	catch(const YAML::Exception&)
	{
		return -1;
	}
#else
#error "no FUZZ_* target selected"
#endif
	return 0;
}
