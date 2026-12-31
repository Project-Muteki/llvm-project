//===-- BareMetal.cpp - Bare Metal ToolChain --------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "BareMetal.h"

#include "Gnu.h"
#include "clang/Driver/CommonArgs.h"
#include "clang/Driver/InputInfo.h"

#include "Arch/AArch64.h"
#include "Arch/ARM.h"
#include "Arch/RISCV.h"
#include "clang/Driver/Compilation.h"
#include "clang/Driver/Driver.h"
#include "clang/Driver/MultilibBuilder.h"
#include "clang/Options/Options.h"
#include "llvm/Option/ArgList.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/VirtualFileSystem.h"

using namespace llvm::opt;
using namespace clang;
using namespace clang::driver;
using namespace clang::driver::tools;
using namespace clang::driver::toolchains;

static bool isRISCVBareMetal(const llvm::Triple &Triple) {
  if (!Triple.isRISCV())
    return false;

  if (Triple.getVendor() != llvm::Triple::UnknownVendor)
    return false;

  if (Triple.getOS() != llvm::Triple::UnknownOS)
    return false;

  return Triple.getEnvironmentName() == "elf";
}

/// Is the triple powerpc[64][le]-*-none-eabi?
static bool isPPCBareMetal(const llvm::Triple &Triple) {
  return Triple.isPPC() && Triple.getOS() == llvm::Triple::UnknownOS &&
         Triple.getEnvironment() == llvm::Triple::EABI;
}

/// Is the triple {ix86,x86_64}-*-none-elf?
static bool isX86BareMetal(const llvm::Triple &Triple) {
  return Triple.isX86() && Triple.getOS() == llvm::Triple::UnknownOS &&
         Triple.getEnvironmentName() == "elf";
}

/// Is the triple loongarch{32,64}-*-none-elf?
static bool isLoongArchBareMetal(const llvm::Triple &Triple) {
  return Triple.isLoongArch() && Triple.getOS() == llvm::Triple::UnknownOS &&
         Triple.getEnvironmentName() == "elf";
}

/// Is the triple csky-*-none-*?
static bool isCSKYBareMetal(const llvm::Triple &Triple) {
  return Triple.isCSKY() && Triple.getOS() == llvm::Triple::UnknownOS;
}

static bool findRISCVMultilibs(const Driver &D,
                               const llvm::Triple &TargetTriple,
                               const ArgList &Args, DetectedMultilibs &Result) {
  Multilib::flags_list Flags;
  std::string Arch = riscv::getRISCVArch(Args, TargetTriple);
  StringRef Abi = tools::riscv::getRISCVABI(Args, TargetTriple);

  if (TargetTriple.isRISCV64()) {
    MultilibBuilder Imac =
        MultilibBuilder().flag("-march=rv64imac").flag("-mabi=lp64");
    MultilibBuilder Imafdc = MultilibBuilder("/rv64imafdc/lp64d")
                                 .flag("-march=rv64imafdc")
                                 .flag("-mabi=lp64d");

    // Multilib reuse
    bool UseImafdc =
        (Arch == "rv64imafdc") || (Arch == "rv64gc"); // gc => imafdc

    addMultilibFlag((Arch == "rv64imac"), "-march=rv64imac", Flags);
    addMultilibFlag(UseImafdc, "-march=rv64imafdc", Flags);
    addMultilibFlag(Abi == "lp64", "-mabi=lp64", Flags);
    addMultilibFlag(Abi == "lp64d", "-mabi=lp64d", Flags);

    Result.Multilibs =
        MultilibSetBuilder().Either(Imac, Imafdc).makeMultilibSet();
    return Result.Multilibs.select(D, Flags, Result.SelectedMultilibs);
  }
  if (TargetTriple.isRISCV32()) {
    MultilibBuilder Imac =
        MultilibBuilder().flag("-march=rv32imac").flag("-mabi=ilp32");
    MultilibBuilder I = MultilibBuilder("/rv32i/ilp32")
                            .flag("-march=rv32i")
                            .flag("-mabi=ilp32");
    MultilibBuilder Im = MultilibBuilder("/rv32im/ilp32")
                             .flag("-march=rv32im")
                             .flag("-mabi=ilp32");
    MultilibBuilder Iac = MultilibBuilder("/rv32iac/ilp32")
                              .flag("-march=rv32iac")
                              .flag("-mabi=ilp32");
    MultilibBuilder Imafc = MultilibBuilder("/rv32imafc/ilp32f")
                                .flag("-march=rv32imafc")
                                .flag("-mabi=ilp32f");

    // Multilib reuse
    bool UseI = (Arch == "rv32i") || (Arch == "rv32ic");    // ic => i
    bool UseIm = (Arch == "rv32im") || (Arch == "rv32imc"); // imc => im
    bool UseImafc = (Arch == "rv32imafc") || (Arch == "rv32imafdc") ||
                    (Arch == "rv32gc"); // imafdc,gc => imafc

    addMultilibFlag(UseI, "-march=rv32i", Flags);
    addMultilibFlag(UseIm, "-march=rv32im", Flags);
    addMultilibFlag((Arch == "rv32iac"), "-march=rv32iac", Flags);
    addMultilibFlag((Arch == "rv32imac"), "-march=rv32imac", Flags);
    addMultilibFlag(UseImafc, "-march=rv32imafc", Flags);
    addMultilibFlag(Abi == "ilp32", "-mabi=ilp32", Flags);
    addMultilibFlag(Abi == "ilp32f", "-mabi=ilp32f", Flags);

    Result.Multilibs =
        MultilibSetBuilder().Either(I, Im, Iac, Imac, Imafc).makeMultilibSet();
    return Result.Multilibs.select(D, Flags, Result.SelectedMultilibs);
  }
  return false;
}

static std::string computeClangRuntimesSysRoot(const Driver &D,
                                               bool IncludeTriple) {
  if (!D.SysRoot.empty())
    return D.SysRoot;

  SmallString<128> SysRootDir(D.Dir);
  llvm::sys::path::append(SysRootDir, "..", "lib", "clang-runtimes");

  if (IncludeTriple)
    llvm::sys::path::append(SysRootDir, D.getTargetTriple());

  return std::string(SysRootDir);
}

// Only Besta automatically looks for a GCC installation. Other targets opt in
// with --gcc-toolchain or --gcc-install-dir.
bool BareMetal::initGCCInstallation(const llvm::Triple &Triple,
                                    const llvm::opt::ArgList &Args) {
  if (Triple.isBestaEABI() || Args.getLastArg(options::OPT_gcc_toolchain) ||
      Args.getLastArg(options::OPT_gcc_install_dir_EQ)) {
    GCCInstallation.init(Triple, Args);
    return GCCInstallation.isValid();
  }
  return false;
}

// This logic is adapted from RISCVToolChain.cpp as part of the ongoing effort
// to merge RISCVToolChain into the Baremetal toolchain. It infers the presence
// of a valid GCC toolchain by checking whether the `crt0.o` file exists in the
// `bin/../<target-triple>/lib` directory.
static bool detectGCCToolchainAdjacent(const Driver &D) {
  SmallString<128> GCCDir;
  llvm::sys::path::append(GCCDir, D.Dir, "..", D.getTargetTriple(),
                          "lib/crt0.o");
  return llvm::sys::fs::exists(GCCDir);
}

// If no sysroot is provided the driver will first attempt to infer it from the
// values of `--gcc-install-dir` or `--gcc-toolchain`, which specify the
// location of a GCC toolchain.
// If neither flag is used, the sysroot defaults to either:
//    - `bin/../<target-triple>`
//    - `bin/../lib/clang-runtimes/<target-triple>`
//
// To use the `clang-runtimes` path, ensure that `../<target-triple>/lib/crt0.o`
// does not exist relative to the driver.
std::string BareMetal::computeSysRoot() const {
  // Don't fall back to generic clang-runtimes for a missing Muteki SDK.
  if (!SysRoot.empty() || getTriple().isBestaEABI())
    return SysRoot;

  // Use the sysroot specified via the `--sysroot` command-line flag, if
  // provided.
  const Driver &D = getDriver();
  if (!D.SysRoot.empty())
    return D.SysRoot;

  // Attempt to infer sysroot from a valid GCC installation.
  // If no valid GCC installation, check for a GCC toolchain alongside Clang.
  SmallString<128> inferredSysRoot;
  if (IsGCCInstallationValid) {
    llvm::sys::path::append(inferredSysRoot, GCCInstallation.getParentLibPath(),
                            "..", GCCInstallation.getTriple().str());
  } else if (detectGCCToolchainAdjacent(D)) {
    // Use the triple as provided to the driver. Unlike the parsed triple
    // this has not been normalized to always contain every field.
    llvm::sys::path::append(inferredSysRoot, D.Dir, "..", D.getTargetTriple());
  }
  // If a valid sysroot was inferred and exists, use it
  if (!inferredSysRoot.empty() && llvm::sys::fs::exists(inferredSysRoot))
    return std::string(inferredSysRoot);

  // Use the clang-runtimes path.
  return computeClangRuntimesSysRoot(D, /*IncludeTriple*/ true);
}

// Arm and Thumb share one Arm-state compiler-rt archive.
static constexpr llvm::StringLiteral BestaBuiltins =
    "libclang_rt.builtins-armv4t.a";

std::string BareMetal::getCompilerRT(const ArgList &Args, StringRef Component,
                                     FileType Type, bool IsFortran) const {
  if (BestaLLVMSDK && Component == "builtins" && Type == FT_Static && !IsFortran)
    return (getCompilerRTPath() + "/" + BestaBuiltins).str();
  return ToolChain::getCompilerRT(Args, Component, Type, IsFortran);
}

std::string BareMetal::getCompilerRTPath() const {
  if (BestaLLVMSDK)
    return SysRoot + "/lib";
  const Driver &D = getDriver();
  if (IsGCCInstallationValid || detectGCCToolchainAdjacent(getDriver())) {
    SmallString<128> Path(D.ResourceDir);
    llvm::sys::path::append(Path, "lib");
    return std::string(Path.str());
  }
  return ToolChain::getCompilerRTPath();
}

static void addMultilibsFilePaths(const Driver &D, const MultilibSet &Multilibs,
                                  const Multilib &Multilib,
                                  StringRef InstallPath,
                                  ToolChain::path_list &Paths) {
  if (const auto &PathsCallback = Multilibs.filePathsCallback())
    for (const auto &Path : PathsCallback(Multilib))
      addPathIfExists(D, InstallPath + Path, Paths);
}

// Muteki has a single multilib. Keep SDK paths separate from the generic
// Clang runtime directories, even when the SDK is absent (compile-only).
void BareMetal::initBestaPaths(const ArgList &Args) {
  const Driver &D = getDriver();
  getFilePaths().clear();
  getLibraryPaths().clear();
  SysRoot = D.SysRoot;
  const Arg *GCC = Args.getLastArg(options::OPT_gcc_toolchain,
                                   options::OPT_gcc_install_dir_EQ,
                                   options::OPT_gcc_triple_EQ);
  if (!SysRoot.empty()) {
    // The marker survives partial installs and is present during bootstrap.
    // Also recognize C sysroots built before the marker was introduced.
    auto &VFS = D.getVFS();
    BestaLLVMSDK = VFS.exists(SysRoot + "/lib/besta-llvm") ||
                   VFS.exists(SysRoot + "/lib/" + BestaBuiltins) ||
                   (VFS.exists(SysRoot + "/lib/libunwind.a") &&
                    VFS.exists(SysRoot + "/lib/crtbegin.o"));
  } else if (!GCC) {
    SmallString<128> Root(D.Dir);
    llvm::sys::path::append(Root, "..", "lib", "clang-runtimes",
                            "arm-besta-none-eabi");
    llvm::sys::path::remove_dots(Root, /*remove_dot_dot=*/true);
    if (D.getVFS().exists(Root)) {
      BestaLLVMSDK = true;
      SysRoot = std::string(Root);
    }
  }

  if (BestaLLVMSDK && GCC)
    D.Diag(diag::err_drv_besta_incompatible_sdk) << GCC->getAsString(Args) << 1;
  if (const Arg *A = Args.getLastArg(options::OPT_stdlib_EQ)) {
    if (GetCXXStdlibType(Args) != GetDefaultCXXStdlibType())
      D.Diag(diag::err_drv_besta_incompatible_sdk)
          << A->getAsString(Args) << BestaLLVMSDK;
  }
  if (BestaLLVMSDK) {
    Multilibs.push_back(Multilib());
    SelectedMultilibs.push_back(Multilib());
    getFilePaths().push_back(SysRoot + "/lib");
    return;
  }

  IsGCCInstallationValid = initGCCInstallation(getTriple(), Args);
  SmallString<128> Prefix(D.Dir);
  if (IsGCCInstallationValid) {
    Multilibs = GCCInstallation.getMultilibs();
    SelectedMultilibs.push_back(GCCInstallation.getMultilib());
    getFilePaths().push_back(GCCInstallation.getInstallPath().str());
    Prefix = GCCInstallation.getParentLibPath();
  }
  llvm::sys::path::append(Prefix, "..");
  llvm::sys::path::remove_dots(Prefix, /*remove_dot_dot=*/true);
  if (Prefix.empty())
    Prefix = ".";
  if (IsGCCInstallationValid)
    getProgramPaths().insert(getProgramPaths().begin(),
                             (Prefix + "/bin").str());
  if (SysRoot.empty()) {
    llvm::sys::path::append(Prefix, arm::BestaGCCTriple);
    if (IsGCCInstallationValid || D.getVFS().exists(Prefix))
      SysRoot = std::string(Prefix);
  }
  if (!SysRoot.empty())
    getFilePaths().push_back(SysRoot + "/lib");
}

BareMetal::BareMetal(const Driver &D, const llvm::Triple &Triple,
                     const ArgList &Args)
    : Generic_ELF(D, Triple, Args) {
  if (Triple.isBestaEABI()) {
    initBestaPaths(Args);
    return;
  }
  IsGCCInstallationValid = initGCCInstallation(Triple, Args);
  std::string ComputedSysRoot = computeSysRoot();
  if (IsGCCInstallationValid) {
    if (!isRISCVBareMetal(Triple) && !isCSKYBareMetal(Triple))
      D.Diag(clang::diag::warn_drv_multilib_not_available_for_target);

    Multilibs = GCCInstallation.getMultilibs();
    SelectedMultilibs.assign({GCCInstallation.getMultilib()});

    path_list &Paths = getFilePaths();
    // Add toolchain/multilib specific file paths. Multilib layouts that do
    // not provide their own file paths (e.g. CSKY) use the OS suffix of the
    // selected multilib instead.
    std::string MultilibSuffix;
    if (Multilibs.filePathsCallback())
      addMultilibsFilePaths(D, Multilibs, SelectedMultilibs.back(),
                            GCCInstallation.getInstallPath(), Paths);
    else
      MultilibSuffix = SelectedMultilibs.back().osSuffix();
    // Adding filepath for locating crt{begin,end}.o files.
    Paths.push_back(GCCInstallation.getInstallPath().str() + MultilibSuffix);
    // Adding filepath for locating crt0.o file.
    Paths.push_back(ComputedSysRoot + "/lib" + MultilibSuffix);

    ToolChain::path_list &PPaths = getProgramPaths();
    // Multilib cross-compiler GCC installations put ld in a triple-prefixed
    // directory off of the parent of the GCC installation.
    PPaths.push_back(Twine(GCCInstallation.getParentLibPath() + "/../" +
                           GCCInstallation.getTriple().str() + "/bin")
                         .str());
    PPaths.push_back((GCCInstallation.getParentLibPath() + "/../bin").str());
  } else {
    getProgramPaths().push_back(getDriver().Dir);
    findMultilibs(D, Triple, Args);
    const SmallString<128> SysRootDir(computeSysRoot());
    if (!SysRootDir.empty()) {
      for (const Multilib &M : getOrderedMultilibs()) {
        SmallString<128> Dir(SysRootDir);
        llvm::sys::path::append(Dir, M.osSuffix(), "lib");
        getFilePaths().push_back(std::string(Dir));
        getLibraryPaths().push_back(std::string(Dir));
      }
    }
  }
}

void BareMetal::findMultilibs(const Driver &D, const llvm::Triple &Triple,
                              const ArgList &Args) {
  // Look for a multilib.yaml before trying target-specific hardwired logic.
  std::string FallbackDir =
      computeClangRuntimesSysRoot(D, /*IncludeTriple=*/false);
  if (loadMultilibsFromYAML(Args, D, FallbackDir)) {
    SysRoot = FallbackDir;
  } else if (isRISCVBareMetal(Triple) && !detectGCCToolchainAdjacent(D)) {
    DetectedMultilibs Result;
    if (findRISCVMultilibs(D, Triple, Args, Result)) {
      SelectedMultilibs = Result.SelectedMultilibs;
      Multilibs = Result.Multilibs;
    }
  }
}

bool BareMetal::handlesTarget(const llvm::Triple &Triple) {
  return arm::isARMEABIBareMetal(Triple) ||
         aarch64::isAArch64BareMetal(Triple) || isRISCVBareMetal(Triple) ||
         isPPCBareMetal(Triple) || isX86BareMetal(Triple) ||
         isLoongArchBareMetal(Triple) || isCSKYBareMetal(Triple);
}

Tool *BareMetal::buildLinker() const {
  return new tools::baremetal::Linker(*this);
}

Tool *BareMetal::buildStaticLibTool() const {
  return new tools::baremetal::StaticLibTool(*this);
}

ToolChain::CXXStdlibType BareMetal::GetDefaultCXXStdlibType() const {
  if ((getTriple().isBestaEABI() && !BestaLLVMSDK) ||
      ((getTriple().isRISCV() || getTriple().isCSKY()) &&
       IsGCCInstallationValid))
    return ToolChain::CST_Libstdcxx;
  return ToolChain::CST_Libcxx;
}

ToolChain::RuntimeLibType BareMetal::GetDefaultRuntimeLibType() const {
  if ((getTriple().isBestaEABI() && !BestaLLVMSDK) ||
      ((getTriple().isRISCV() || getTriple().isCSKY()) &&
       IsGCCInstallationValid))
    return ToolChain::RLT_Libgcc;
  return ToolChain::RLT_CompilerRT;
}

// Host build-time defaults (CLANG_DEFAULT_CXX_STDLIB and CLANG_DEFAULT_RTLIB)
// do not describe either Besta SDK.
ToolChain::CXXStdlibType
BareMetal::GetCXXStdlibType(const ArgList &Args) const {
  if (getTriple().isBestaEABI() && !Args.hasArg(options::OPT_stdlib_EQ))
    return GetDefaultCXXStdlibType();
  return ToolChain::GetCXXStdlibType(Args);
}

ToolChain::RuntimeLibType
BareMetal::GetRuntimeLibType(const ArgList &Args) const {
  if (getTriple().isBestaEABI() && !Args.hasArg(options::OPT_rtlib_EQ))
    return GetDefaultRuntimeLibType();
  return ToolChain::GetRuntimeLibType(Args);
}

// TODO: Add a validity check for GCCInstallation.
//       If valid, use `UNW_Libgcc`; otherwise, use `UNW_None`.
ToolChain::UnwindLibType
BareMetal::GetUnwindLibType(const llvm::opt::ArgList &Args) const {
  if (BestaLLVMSDK) {
    StringRef Lib = Args.getLastArgValue(options::OPT_unwindlib_EQ, "platform");
    if (Lib == "platform")
      return GetRuntimeLibType(Args) == RLT_None ? UNW_None : UNW_CompilerRT;
    return ToolChain::GetUnwindLibType(Args);
  }
  if (getTriple().isRISCV() || getTriple().isCSKY() ||
      getTriple().isBestaEABI())
    return ToolChain::UNW_None;

  return ToolChain::GetUnwindLibType(Args);
}

void BareMetal::AddClangSystemIncludeArgs(const ArgList &DriverArgs,
                                          ArgStringList &CC1Args) const {
  if (DriverArgs.hasArg(options::OPT_nostdinc))
    return;

  if (!DriverArgs.hasArg(options::OPT_nobuiltininc)) {
    // The builtin include directory does not include any multilib path, as the
    // builtin include files come from clang's build, not a runtimes build.
    SmallString<128> Dir(getDriver().ResourceDir);
    llvm::sys::path::append(Dir, "include");
    addSystemInclude(DriverArgs, CC1Args, Dir.str());
  }

  if (DriverArgs.hasArg(options::OPT_nostdlibinc))
    return;

  const Driver &D = getDriver();

  if (BestaLLVMSDK) {
    addSystemInclude(DriverArgs, CC1Args, SysRoot + "/include");
    return;
  }
  if (std::optional<std::string> Path = getStdlibIncludePath())
    addSystemInclude(DriverArgs, CC1Args, *Path);

  const SmallString<128> SysRootDir(computeSysRoot());
  if (!SysRootDir.empty()) {
    if (getTriple().isCSKY()) {
      // CSKY GCC toolchains share their headers between multilibs and keep
      // fixed headers in sys-include.
      SmallString<128> Dir(SysRootDir);
      llvm::sys::path::append(Dir, "include");
      addSystemInclude(DriverArgs, CC1Args, Dir.str());
      SmallString<128> SysDir(SysRootDir);
      llvm::sys::path::append(SysDir, "sys-include");
      addSystemInclude(DriverArgs, CC1Args, SysDir.str());
    } else {
      for (const Multilib &M : getOrderedMultilibs()) {
        SmallString<128> Dir(SysRootDir);
        llvm::sys::path::append(Dir, M.includeSuffix());
        llvm::sys::path::append(Dir, "include");
        addSystemInclude(DriverArgs, CC1Args, Dir.str());
      }
    }
    SmallString<128> Dir(SysRootDir);
    llvm::sys::path::append(Dir, getTripleString());
    if (D.getVFS().exists(Dir)) {
      llvm::sys::path::append(Dir, "include");
      addSystemInclude(DriverArgs, CC1Args, Dir.str());
    }
  }
}

void BareMetal::addClangTargetOptions(const ArgList &DriverArgs,
                                      ArgStringList &CC1Args, BoundArch BA,
                                      Action::OffloadKind) const {
  CC1Args.push_back("-nostdsysteminc");
}

void BareMetal::addLibStdCxxIncludePaths(
    const llvm::opt::ArgList &DriverArgs,
    llvm::opt::ArgStringList &CC1Args) const {
  if (!IsGCCInstallationValid)
    return;
  const GCCVersion &Version = GCCInstallation.getVersion();
  StringRef TripleStr = GCCInstallation.getTriple().str();
  const Multilib &Multilib = GCCInstallation.getMultilib();
  addLibStdCXXIncludePaths(computeSysRoot() + "/include/c++/" + Version.Text,
                           TripleStr, Multilib.includeSuffix(), DriverArgs,
                           CC1Args);
}

void BareMetal::AddClangCXXStdlibIncludeArgs(const ArgList &DriverArgs,
                                             ArgStringList &CC1Args) const {
  if (DriverArgs.hasArg(options::OPT_nostdinc, options::OPT_nostdlibinc,
                        options::OPT_nostdincxx))
    return;

  if (BestaLLVMSDK) {
    addSystemInclude(DriverArgs, CC1Args, SysRoot + "/include/c++/v1");
    return;
  }
  const Driver &D = getDriver();
  StringRef Target = getTripleString();

  auto AddCXXIncludePath = [&](StringRef Path) {
    std::string Version = detectLibcxxVersion(Path);
    if (Version.empty())
      return;

    {
      // First the per-target include dir: include/<target>/c++/v1.
      SmallString<128> TargetDir(Path);
      llvm::sys::path::append(TargetDir, Target, "c++", Version);
      addSystemInclude(DriverArgs, CC1Args, TargetDir);
    }

    {
      // Then the generic dir: include/c++/v1.
      SmallString<128> Dir(Path);
      llvm::sys::path::append(Dir, "c++", Version);
      addSystemInclude(DriverArgs, CC1Args, Dir);
    }
  };

  switch (GetCXXStdlibType(DriverArgs)) {
  case ToolChain::CST_Libcxx: {
    SmallString<128> P(D.Dir);
    llvm::sys::path::append(P, "..", "include");
    AddCXXIncludePath(P);
    break;
  }
  case ToolChain::CST_Libstdcxx:
    addLibStdCxxIncludePaths(DriverArgs, CC1Args);
    if (getTriple().isBestaEABI() && IsGCCInstallationValid)
      return; // Don't mix in headers from a different GCC version.
    break;
  }

  std::string SysRootDir(computeSysRoot());
  if (SysRootDir.empty())
    return;

  for (const Multilib &M : getOrderedMultilibs()) {
    SmallString<128> Dir(SysRootDir);
    llvm::sys::path::append(Dir, M.gccSuffix());
    switch (GetCXXStdlibType(DriverArgs)) {
    case ToolChain::CST_Libcxx: {
      // First check sysroot/usr/include/c++/v1 if it exists.
      SmallString<128> TargetDir(Dir);
      llvm::sys::path::append(TargetDir, "usr", "include", "c++", "v1");
      if (D.getVFS().exists(TargetDir)) {
        addSystemInclude(DriverArgs, CC1Args, TargetDir.str());
        break;
      }
      // Add generic paths if nothing else succeeded so far.
      llvm::sys::path::append(Dir, "include", "c++", "v1");
      addSystemInclude(DriverArgs, CC1Args, Dir.str());
      break;
    }
    case ToolChain::CST_Libstdcxx: {
      llvm::sys::path::append(Dir, "include", "c++");
      std::error_code EC;
      Generic_GCC::GCCVersion Version = {"", -1, -1, -1, "", "", ""};
      // Walk the subdirs, and find the one with the newest gcc version:
      for (llvm::vfs::directory_iterator
               LI = D.getVFS().dir_begin(Dir.str(), EC),
               LE;
           !EC && LI != LE; LI = LI.increment(EC)) {
        StringRef VersionText = llvm::sys::path::filename(LI->path());
        auto CandidateVersion = Generic_GCC::GCCVersion::Parse(VersionText);
        if (CandidateVersion.Major == -1)
          continue;
        if (CandidateVersion <= Version)
          continue;
        Version = CandidateVersion;
      }
      if (Version.Major != -1) {
        llvm::sys::path::append(Dir, Version.Text);
        addSystemInclude(DriverArgs, CC1Args, Dir.str());
      }
      break;
    }
    }
  }
  switch (GetCXXStdlibType(DriverArgs)) {
  case ToolChain::CST_Libcxx: {
    SmallString<128> Dir(SysRootDir);
    llvm::sys::path::append(Dir, Target, "include", "c++", "v1");
    if (D.getVFS().exists(Dir))
      addSystemInclude(DriverArgs, CC1Args, Dir.str());
    break;
  }
  case ToolChain::CST_Libstdcxx:
    break;
  }
}

void baremetal::StaticLibTool::ConstructJob(Compilation &C, const JobAction &JA,
                                            const InputInfo &Output,
                                            const InputInfoList &Inputs,
                                            const ArgList &Args,
                                            const char *LinkingOutput) const {
  const Driver &D = getToolChain().getDriver();

  // Silence warning for "clang -g foo.o -o foo"
  Args.ClaimAllArgs(options::OPT_g_Group);
  // and "clang -emit-llvm foo.o -o foo"
  Args.ClaimAllArgs(options::OPT_emit_llvm);
  // and for "clang -w foo.o -o foo". Other warning options are already
  // handled somewhere else.
  Args.ClaimAllArgs(options::OPT_w);
  // Silence warnings when linking C code with a C++ '-stdlib' argument.
  Args.ClaimAllArgs(options::OPT_stdlib_EQ);

  // ar tool command "llvm-ar <options> <output_file> <input_files>".
  ArgStringList CmdArgs;
  // Create and insert file members with a deterministic index.
  CmdArgs.push_back("rcsD");
  Args.AddAllArgValues(CmdArgs, options::OPT_Xstatic_lib_tool);
  CmdArgs.push_back(Output.getFilename());

  for (const auto &II : Inputs) {
    if (II.isFilename()) {
      CmdArgs.push_back(II.getFilename());
    }
  }

  // Delete old output archive file if it already exists before generating a new
  // archive file.
  const char *OutputFileName = Output.getFilename();
  if (Output.isFilename() && llvm::sys::fs::exists(OutputFileName)) {
    if (std::error_code EC = llvm::sys::fs::remove(OutputFileName)) {
      D.Diag(diag::err_drv_unable_to_remove_file) << EC.message();
      return;
    }
  }

  const char *Exec = Args.MakeArgString(getToolChain().GetStaticLibToolPath());
  C.addCommand(std::make_unique<Command>(JA, *this,
                                         ResponseFileSupport::AtFileCurCP(),
                                         Exec, CmdArgs, Inputs, Output));
}

// elf2bestape needs a static ELF image with its symbol table intact. Check
// flags forwarded directly to the linker as well as driver options.
static bool checkBestaLinkOptions(const ToolChain &TC, const ArgList &Args,
                                  bool &Relocatable) {
  auto Unsupported = [&](const Arg *A) {
    TC.getDriver().Diag(diag::err_drv_unsupported_opt_for_target)
        << A->getAsString(Args) << TC.getTripleString();
    return false;
  };
  // The SDK has no profiling libc (libc_p.a).
  if (const Arg *A = Args.getLastArg(options::OPT_s, options::OPT_shared,
                                     options::OPT_static_pie, options::OPT_pg,
                                     options::OPT_p))
    return Unsupported(A);
  if (const Arg *A = Args.getLastArg(options::OPT_pie, options::OPT_no_pie);
      A && A->getOption().matches(options::OPT_pie))
    return Unsupported(A);
  if (const Arg *A = Args.getLastArg(options::OPT_fuse_ld_EQ)) {
    StringRef LD = A->getValue();
    if (!LD.empty() && LD != "ld" && LD != "bfd" && LD != "lld" &&
        !llvm::sys::path::is_absolute(LD))
      return Unsupported(A);
  }
  for (const Arg *A :
       Args.filtered(options::OPT_Wl_COMMA, options::OPT_Xlinker))
    for (StringRef Flag : A->getValues()) {
      if (Flag == "-s" || Flag == "-strip-all" || Flag == "--strip-all" ||
          Flag == "-pie" || Flag == "--pie" || Flag == "-shared" ||
          Flag == "--shared")
        return Unsupported(A);
      if (Flag == "-r" || Flag == "--relocatable")
        Relocatable = true;
    }
  return true;
}

// Use exact paths for the standalone SDK, even with -B or -L overrides.
// A missing runtime must not be satisfied by a different SDK.
static bool addBestaLLVMFiles(const BareMetal &TC, const ArgList &Args,
                              ArgStringList &CmdArgs,
                              std::initializer_list<StringRef> Names) {
  for (StringRef Name : Names) {
    std::string Path = (TC.getCompilerRTPath() + "/" + Name).str();
    if (!TC.getVFS().exists(Path)) {
      TC.getDriver().Diag(diag::err_drv_besta_missing_sdk_file) << Path;
      return false;
    }
    CmdArgs.push_back(Args.MakeArgString(Path));
  }
  return true;
}

static bool addBestaLLVMArchives(const BareMetal &TC, const ArgList &Args,
                                 ArgStringList &CmdArgs) {
  CmdArgs.push_back("--start-group");
  if (TC.ShouldLinkCXXStdlib(Args)) {
    if (!addBestaLLVMFiles(TC, Args, CmdArgs, {"libc++.a"}))
      return false;
    if (Args.hasArg(options::OPT_fexperimental_library) &&
        !addBestaLLVMFiles(TC, Args, CmdArgs, {"libc++experimental.a"}))
      return false;
    if (!addBestaLLVMFiles(TC, Args, CmdArgs, {"libc++abi.a", "libm.a"}))
      return false;
  }
  if (TC.GetRuntimeLibType(Args) != ToolChain::RLT_None &&
      !addBestaLLVMFiles(TC, Args, CmdArgs, {BestaBuiltins}))
    return false;
  if (TC.GetUnwindLibType(Args) != ToolChain::UNW_None &&
      !addBestaLLVMFiles(TC, Args, CmdArgs, {"libunwind.a"}))
    return false;
  if (!Args.hasArg(options::OPT_nolibc) &&
      !addBestaLLVMFiles(TC, Args, CmdArgs,
                         {"libc.a", "libmuteki-osdep.a", "libmuteki-shims.a"}))
    return false;
  CmdArgs.push_back("--end-group");
  return true;
}

static bool addBestaCRTs(const ToolChain &TC, const ArgList &Args,
                         ArgStringList &CmdArgs,
                         std::initializer_list<const char *> Names) {
  for (const char *Name : Names) {
    auto Path = TC.GetFilePathIfExists(Name);
    if (!Path) {
      TC.getDriver().Diag(diag::err_drv_besta_missing_sdk_file) << Name;
      return false;
    }
    CmdArgs.push_back(Args.MakeArgString(*Path));
  }
  return true;
}

void baremetal::Linker::ConstructJob(Compilation &C, const JobAction &JA,
                                     const InputInfo &Output,
                                     const InputInfoList &Inputs,
                                     const ArgList &Args,
                                     const char *LinkingOutput) const {
  ArgStringList CmdArgs;

  auto &TC = static_cast<const toolchains::BareMetal &>(getToolChain());
  const Driver &D = getToolChain().getDriver();
  const llvm::Triple::ArchType Arch = TC.getArch();
  const llvm::Triple &Triple = getToolChain().getEffectiveTriple();
  const bool IsBesta = Triple.isBestaEABI();
  // --ld-path selects an executable, not a linker flavor. The Muteki GNU
  // linker remains available with -fuse-ld=ld or -fuse-ld=bfd.
  const bool UseBestaLLD =
      IsBesta && Args.getLastArgValue(options::OPT_fuse_ld_EQ, "lld") == "lld";
  bool PartialBestaLink = IsBesta && Args.hasArg(options::OPT_r);
  if (IsBesta && !checkBestaLinkOptions(TC, Args, PartialBestaLink))
    return;
  const bool IsStaticPIE = getStaticPIE(Args, TC);
  const bool NeedCRTs =
      !PartialBestaLink &&
      !Args.hasArg(options::OPT_nostdlib, options::OPT_nostartfiles);
  const bool NeedLibs =
      !PartialBestaLink &&
      !Args.hasArg(options::OPT_nostdlib, options::OPT_nodefaultlibs);
  const bool BestaLLVM = TC.hasBestaLLVMSDK();
  if (IsBesta && NeedLibs) {
    auto CheckLibrary = [&](OptSpecifier Opt, StringRef GNU, StringRef LLVM,
                            unsigned InvalidName) {
      const Arg *A = Args.getLastArg(Opt);
      if (!A)
        return true;
      StringRef Lib = A->getValue();
      if (Lib == "platform" || Lib == "none" || Lib == (BestaLLVM ? LLVM : GNU))
        return true;
      if (Lib == (BestaLLVM ? GNU : LLVM))
        D.Diag(diag::err_drv_besta_incompatible_sdk)
            << A->getAsString(Args) << BestaLLVM;
      else
        D.Diag(InvalidName) << A->getAsString(Args);
      return false;
    };
    if (!CheckLibrary(options::OPT_rtlib_EQ, "libgcc", "compiler-rt",
                      diag::err_drv_invalid_rtlib_name) ||
        !CheckLibrary(options::OPT_unwindlib_EQ, "libgcc", "libunwind",
                      diag::err_drv_invalid_unwindlib_name))
      return;
  }
  if (IsBesta && NeedLibs && !TC.hasValidGCCInstallation() &&
      TC.GetRuntimeLibType(Args) == ToolChain::RLT_Libgcc) {
    D.Diag(diag::err_drv_besta_missing_sdk_file) << "libgcc.a";
    return;
  }

  std::string SysRoot = IsBesta ? TC.computeSysRoot() : D.SysRoot;
  if (!SysRoot.empty())
    CmdArgs.push_back(Args.MakeArgString("--sysroot=" + SysRoot));

  CmdArgs.push_back("-Bstatic");
  if (IsStaticPIE) {
    CmdArgs.push_back("-pie");
    CmdArgs.push_back("--no-dynamic-linker");
    CmdArgs.push_back("-z");
    CmdArgs.push_back("text");
  }

  if (IsBesta) {
    CmdArgs.append({"-m", "armelf_besta"});
    if (!PartialBestaLink) {
      if (UseBestaLLD)
        CmdArgs.push_back("--emit-relocs");
      else
        CmdArgs.append({"-X", "-d", "-q"});
      // Neither linker emits relocations for absolute addresses in generated
      // Arm/Thumb veneers. elf2bestape cannot rebase those literals.
      CmdArgs.push_back("--pic-veneer");
      CmdArgs.append({"-z", "max-page-size=0x1000", "-z", "separate-code"});
    }
  } else if (const char *LDMOption = getLDMOption(TC.getTriple(), Args)) {
    CmdArgs.push_back("-m");
    CmdArgs.push_back(LDMOption);
  } else {
    D.Diag(diag::err_target_unknown_triple) << Triple.str();
    return;
  }

  if (Triple.isLoongArch() || Triple.isRISCV()) {
    CmdArgs.push_back("-X");
    if (Args.hasArg(options::OPT_mno_relax))
      CmdArgs.push_back("--no-relax");
  }

  if (Triple.isARM() || Triple.isThumb()) {
    bool IsBigEndian = arm::isARMBigEndian(Triple, Args);
    if (IsBigEndian)
      arm::appendBE8LinkFlag(Args, CmdArgs, Triple);
    CmdArgs.push_back(IsBigEndian ? "-EB" : "-EL");
  } else if (Triple.isAArch64()) {
    CmdArgs.push_back(Arch == llvm::Triple::aarch64_be ? "-EB" : "-EL");
  }

  const char *CRTBegin, *CRTEnd = nullptr;
  if (NeedCRTs && BestaLLVM) {
    if (!addBestaLLVMFiles(TC, Args, CmdArgs, {"crtbegin.o", "crt0.o"}))
      return;
  } else if (NeedCRTs && IsBesta) {
    TC.addFastMathRuntimeIfAvailable(Args, CmdArgs);
    if (!addBestaCRTs(TC, Args, CmdArgs, {"crti.o", "crtbegin.o", "crt0.o"}))
      return;
  } else if (NeedCRTs) {
    if (!Args.hasArg(options::OPT_r)) {
      const char *crt = "crt0.o";
      if (IsStaticPIE)
        crt = "rcrt1.o";
      CmdArgs.push_back(Args.MakeArgString(TC.GetFilePath(crt)));
    }
    if (TC.hasValidGCCInstallation() || detectGCCToolchainAdjacent(D)) {
      if (Triple.isCSKY())
        CmdArgs.push_back(Args.MakeArgString(TC.GetFilePath("crti.o")));
      auto RuntimeLib = TC.GetRuntimeLibType(Args);
      switch (RuntimeLib) {
      case ToolChain::RLT_None:
        CRTBegin = nullptr;
        CRTEnd = nullptr;
        break;
      case ToolChain::RLT_Libgcc:
        CRTBegin = IsStaticPIE ? "crtbeginS.o" : "crtbegin.o";
        CRTEnd = IsStaticPIE ? "crtendS.o" : "crtend.o";
        break;
      case ToolChain::RLT_CompilerRT:
        CRTBegin =
            TC.getCompilerRTArgString(Args, "crtbegin", ToolChain::FT_Object);
        CRTEnd =
            TC.getCompilerRTArgString(Args, "crtend", ToolChain::FT_Object);
        break;
      }
      if (CRTBegin)
        CmdArgs.push_back(Args.MakeArgString(TC.GetFilePath(CRTBegin)));
    }
  }

  Args.addAllArgs(CmdArgs, {options::OPT_L});
  TC.AddFilePathLibArgs(Args, CmdArgs);
  if (IsBesta) // -r is already forwarded by AddLinkerInputs.
    Args.addAllArgs(CmdArgs,
                    {options::OPT_u, options::OPT_T_Group, options::OPT_t});
  else
    Args.addAllArgs(CmdArgs, {options::OPT_u, options::OPT_T_Group,
                              options::OPT_s, options::OPT_t, options::OPT_r});

  for (const auto &LibPath : TC.getLibraryPaths())
    CmdArgs.push_back(Args.MakeArgString(llvm::Twine("-L", LibPath)));

  if (auto LTO = TC.getLTOMode(Args); LTO != LTOK_None)
    addLTOOptions(TC, Args, CmdArgs, Output, Inputs, LTO == LTOK_Thin);

  AddLinkerInputs(TC, Inputs, Args, CmdArgs, JA);
  if (!IsBesta || NeedLibs)
    TC.addProfileRTLibs(Args, CmdArgs);

  if (!BestaLLVM && !PartialBestaLink && TC.ShouldLinkCXXStdlib(Args)) {
    bool OnlyLibstdcxxStatic = Args.hasArg(options::OPT_static_libstdcxx) &&
                               !Args.hasArg(options::OPT_static) && !IsBesta;
    if (OnlyLibstdcxxStatic)
      CmdArgs.push_back("-Bstatic");
    TC.AddCXXStdlibLibArgs(Args, CmdArgs);
    if (OnlyLibstdcxxStatic)
      CmdArgs.push_back("-Bdynamic");
    CmdArgs.push_back("-lm");
  }

  if (NeedLibs && BestaLLVM) {
    if (!addBestaLLVMArchives(TC, Args, CmdArgs))
      return;
  } else if (NeedLibs) {
    CmdArgs.push_back("--start-group");
    AddRunTimeLibs(TC, D, CmdArgs, Args);
    if (!Args.hasArg(options::OPT_nolibc)) {
      if (IsBesta && Args.hasArg(options::OPT_g_Group))
        CmdArgs.push_back("-lg");
      CmdArgs.push_back("-lc");
      if (IsBesta)
        CmdArgs.append({"-lmuteki-osdep", "-lmuteki-shims"});
    }
    if (Triple.isCSKY())
      CmdArgs.push_back(Args.hasArg(options::OPT_msim) ? "-lsemi" : "-lnosys");
    else if (!IsBesta &&
             (TC.hasValidGCCInstallation() || detectGCCToolchainAdjacent(D)))
      CmdArgs.push_back("-lgloss");
    CmdArgs.push_back("--end-group");
  }

  if (NeedCRTs && BestaLLVM) {
    if (!addBestaLLVMFiles(TC, Args, CmdArgs, {"crtend.o"}))
      return;
  } else if (NeedCRTs && IsBesta) {
    if (!addBestaCRTs(TC, Args, CmdArgs, {"crtend.o", "crtn.o"}))
      return;
  } else if (NeedCRTs &&
             (TC.hasValidGCCInstallation() || detectGCCToolchainAdjacent(D))) {
    if (CRTEnd)
      CmdArgs.push_back(Args.MakeArgString(TC.GetFilePath(CRTEnd)));
    if (Triple.isCSKY())
      CmdArgs.push_back(Args.MakeArgString(TC.GetFilePath("crtn.o")));
  }

  // The R_ARM_TARGET2 relocation must be treated as R_ARM_REL32 on arm*-*-elf
  // and arm*-*-eabi (the default is R_ARM_GOT_PREL, used on arm*-*-linux and
  // arm*-*-*bsd).
  if (arm::isARMEABIBareMetal(TC.getTriple()))
    CmdArgs.push_back("--target2=rel");

  CmdArgs.push_back("-o");
  CmdArgs.push_back(Output.getFilename());

  // Do not let the host Clang's configured linker override the Besta default.
  std::string Linker =
      IsBesta && !Args.hasArg(options::OPT_fuse_ld_EQ, options::OPT_ld_path_EQ)
          ? TC.GetProgramPath("ld.lld")
          : TC.GetLinkerPath();
  if (IsBesta && !UseBestaLLD && (NeedCRTs || NeedLibs) &&
      !llvm::sys::fs::can_execute(Linker)) {
    D.Diag(diag::err_drv_besta_missing_sdk_file) << Linker;
    return;
  }
  C.addCommand(std::make_unique<Command>(
      JA, *this, ResponseFileSupport::AtFileCurCP(), Args.MakeArgString(Linker),
      CmdArgs, Inputs, Output));
}

// BareMetal toolchain allows all sanitizers where the compiler generates valid
// code, ignoring all runtime library support issues on the assumption that
// baremetal targets typically implement their own runtime support.
SanitizerMask
BareMetal::getSupportedSanitizers(BoundArch BA,
                                  Action::OffloadKind DeviceOffloadKind) const {
  const bool IsX86_64 = getTriple().getArch() == llvm::Triple::x86_64;
  const bool IsAArch64 = getTriple().getArch() == llvm::Triple::aarch64 ||
                         getTriple().getArch() == llvm::Triple::aarch64_be;
  const bool IsRISCV64 = getTriple().isRISCV64();
  SanitizerMask Res = ToolChain::getSupportedSanitizers(BA, DeviceOffloadKind);
  Res |= SanitizerKind::Address;
  Res |= SanitizerKind::KernelAddress;
  Res |= SanitizerKind::PointerCompare;
  Res |= SanitizerKind::PointerSubtract;
  Res |= SanitizerKind::Fuzzer;
  Res |= SanitizerKind::FuzzerNoLink;
  Res |= SanitizerKind::Vptr;
  Res |= SanitizerKind::SafeStack;
  Res |= SanitizerKind::Thread;
  Res |= SanitizerKind::Scudo;
  if (IsX86_64 || IsAArch64 || IsRISCV64) {
    Res |= SanitizerKind::HWAddress;
    Res |= SanitizerKind::KernelHWAddress;
  }
  return Res;
}
