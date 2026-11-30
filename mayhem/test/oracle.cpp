// Functional oracle for mayhem/test.sh: known files -> asserted parse results, through the same public
// APIs the harnesses drive. Prints one "PASS <name>" / "FAIL <name>: why" line per check.
#include "scopehal.h"
#include "scopeprotocols.h"
#include "TouchstoneParser.h"
#include <cmath>
#include <cstdio>
#include <string>

static int g_pass = 0, g_fail = 0;
static void Check(const std::string& name, bool ok, const std::string& why)
{
	if(ok) { printf("PASS %s\n", name.c_str()); g_pass++; }
	else   { printf("FAIL %s: %s\n", name.c_str(), why.c_str()); g_fail++; }
}
static bool Near(double a, double b, double eps = 1e-4) { return std::fabs(a - b) <= eps * (1 + std::fabs(b)); }

static std::string Write(const std::string& name, const std::string& body)
{
	std::string p = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/scopehal_oracle_" + name;
	FILE* fp = fopen(p.c_str(), "wb");
	fwrite(body.data(), 1, body.size(), fp);
	fclose(fp);
	return p;
}

static void SetFile(Filter* f, const std::string& path)
{
	for(auto it = f->GetParamBegin(); it != f->GetParamEnd(); it++)
		if(it->second.GetType() == FilterParameter::TYPE_FILENAME) { it->second.SetFileName(path); return; }
}

template<class W> static std::string Samples(WaveformBase* w)
{
	auto x = dynamic_cast<W*>(w);
	if(!x) return "";
	x->PrepareForCpuAccess();
	std::string s;
	char buf[64];
	for(size_t i = 0; i < x->m_samples.size(); i++) { snprintf(buf, sizeof(buf), "%s%g", i ? "," : "", (double)x->m_samples[i]); s += buf; }
	return s;
}
static std::string AnySamples(WaveformBase* w)
{
	if(!w) return "<null>";
	auto s = Samples<UniformAnalogWaveform>(w);
	if(s.empty()) s = Samples<SparseAnalogWaveform>(w);
	if(s.empty()) s = Samples<SparseDigitalWaveform>(w);
	return s;
}

static void TestCSV()
{
	auto f = new CSVImportFilter("#ffffff");
	f->AddRef();
	SetFile(f, Write("a.csv", "Time,CH1,CH2\n0,1.5,-2\n1e-9,2.5,0.25\n2e-9,-1,4\n3e-9,0,8\n"));
	Check("csv.streams", f->GetStreamCount() == 2, "stream count " + std::to_string(f->GetStreamCount()));
	if(f->GetStreamCount() == 2)
	{
		auto a = AnySamples(f->GetData(0)), b = AnySamples(f->GetData(1));
		Check("csv.ch1", a == "1.5,2.5,-1,0", "ch1=" + a);
		Check("csv.ch2", b == "-2,0.25,4,8", "ch2=" + b);
		Check("csv.name", f->GetStreamName(0) == "CH1", "name0=" + f->GetStreamName(0));
	}
	f->Release();
}

static void TestTouchstone()
{
	TouchstoneParser p;
	SParameters s;
	auto path = Write("a.s2p",
		"! test\n# GHZ S MA R 50\n"
		"1.0 0.5 10 0.9 -20 0.1 30 0.25 40\n"
		"2.0 0.4 0  0.8 -90 0.2 45 0.3  -45\n");
	bool ok = p.Load(path, s);
	Check("s2p.load", ok, "Load() returned false");
	if(!ok) return;
	Check("s2p.ports", s.GetNumPorts() == 2, "ports " + std::to_string(s.GetNumPorts()));
	auto& s11 = s[SPair(1, 1)];
	auto& s21 = s[SPair(2, 1)];
	Check("s2p.points", s11.size() == 2 && s21.size() == 2, "points " + std::to_string(s11.size()));
	if(s11.size() == 2 && s21.size() == 2)
	{
		Check("s2p.s11.freq", Near(s11[1].m_frequency, 2e9), std::to_string(s11[1].m_frequency));
		Check("s2p.s11.mag", Near(s11[0].m_amplitude, 0.5), std::to_string(s11[0].m_amplitude));
		Check("s2p.s21.mag", Near(s21[1].m_amplitude, 0.8), std::to_string(s21[1].m_amplitude));
		Check("s2p.s21.phase", Near(s21[1].m_phase, -M_PI / 2), std::to_string(s21[1].m_phase));
	}
}

static void TestVCD()
{
	auto f = new VCDImportFilter("#ffffff");
	f->AddRef();
	SetFile(f, Write("a.vcd",
		"$timescale 1ns $end\n$scope module top $end\n$var wire 1 ! clk $end\n$upscope $end\n$enddefinitions $end\n"
		"#0\n$dumpvars\n0!\n$end\n#10\n1!\n#20\n0!\n#30\n1!\n"));
	Check("vcd.streams", f->GetStreamCount() >= 1, "stream count " + std::to_string(f->GetStreamCount()));
	if(f->GetStreamCount() >= 1)
	{
		auto a = AnySamples(f->GetData(0));
		Check("vcd.clk", a == "0,1,0,1", "clk=" + a);
	}
	f->Release();
}

int main()
{
	if(!VulkanInit(true)) { printf("FAIL vulkan-init\n"); return 1; }
	TransportStaticInit();
	DriverStaticInit();
	ScopeProtocolStaticInit();
	TestCSV();
	TestTouchstone();
	TestVCD();
	printf("RESULT passed=%d failed=%d\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
