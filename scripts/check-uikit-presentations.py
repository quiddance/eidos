#!/usr/bin/env python3
"""Build/run scoped XCTest UI tests against installed normal Eidos presentation apps."""
import argparse,json,shutil,subprocess,time,os,signal,plistlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser(description=__doc__);p.add_argument('output',type=Path);p.add_argument('--udid')
m=p.add_mutually_exclusive_group(required=True);m.add_argument('--build-only',action='store_true');m.add_argument('--run-only',action='store_true');args=p.parse_args()
output=args.output.resolve();output.mkdir(parents=True,exist_ok=True)
project=output/'PresentationUITests.xcodeproj';derived=output/'derived'
if args.build_only:
    project.mkdir(exist_ok=True);shutil.copy2(ROOT/'scripts/UIKitPresentationTests.swift',output/'UIKitPresentationTests.swift')
    (project/'project.pbxproj').write_text('''// !$*UTF8*$!
{ archiveVersion = 1; classes = {}; objectVersion = 56; objects = {
 A00000000000000000000001 = {isa = PBXProject; buildConfigurationList = A00000000000000000000002; compatibilityVersion = "Xcode 14.0"; developmentRegion = en; knownRegions = (en,Base); mainGroup = A00000000000000000000003; productRefGroup = A00000000000000000000004; projectDirPath = ""; projectRoot = ""; targets = (A00000000000000000000005);};
 A00000000000000000000002 = {isa = XCConfigurationList; buildConfigurations = (A00000000000000000000006); defaultConfigurationIsVisible = 0; defaultConfigurationName = Debug;};
 A00000000000000000000003 = {isa = PBXGroup; children = (A00000000000000000000007,A00000000000000000000004); sourceTree = "<group>";};
 A00000000000000000000004 = {isa = PBXGroup; children = (A00000000000000000000008); name = Products; sourceTree = "<group>";};
 A00000000000000000000005 = {isa = PBXNativeTarget; buildConfigurationList = A00000000000000000000009; buildPhases = (A0000000000000000000000A,A0000000000000000000000B); buildRules = (); dependencies = (); name = PresentationUITests; productName = PresentationUITests; productReference = A00000000000000000000008; productType = "com.apple.product-type.bundle.ui-testing";};
 A00000000000000000000006 = {isa = XCBuildConfiguration; name = Debug; buildSettings = {SDKROOT = iphoneos; IPHONEOS_DEPLOYMENT_TARGET = 16.0; SWIFT_VERSION = 5.0;};};
 A00000000000000000000007 = {isa = PBXFileReference; lastKnownFileType = sourcecode.swift; path = UIKitPresentationTests.swift; sourceTree = "<group>";};
 A00000000000000000000008 = {isa = PBXFileReference; explicitFileType = wrapper.cfbundle; path = PresentationUITests.xctest; sourceTree = BUILT_PRODUCTS_DIR;};
 A00000000000000000000009 = {isa = XCConfigurationList; buildConfigurations = (A0000000000000000000000C); defaultConfigurationIsVisible = 0; defaultConfigurationName = Debug;};
 A0000000000000000000000A = {isa = PBXSourcesBuildPhase; buildActionMask = 2147483647; files = (A0000000000000000000000D); runOnlyForDeploymentPostprocessing = 0;};
 A0000000000000000000000B = {isa = PBXFrameworksBuildPhase; buildActionMask = 2147483647; files = (); runOnlyForDeploymentPostprocessing = 0;};
 A0000000000000000000000C = {isa = XCBuildConfiguration; name = Debug; buildSettings = {PRODUCT_BUNDLE_IDENTIFIER = dev.eidos.presentationtests; PRODUCT_NAME = "$(TARGET_NAME)"; GENERATE_INFOPLIST_FILE = YES; SDKROOT = iphoneos; SUPPORTED_PLATFORMS = iphonesimulator; IPHONEOS_DEPLOYMENT_TARGET = 16.0; TARGETED_DEVICE_FAMILY = "1,2"; SWIFT_VERSION = 5.0; CODE_SIGN_IDENTITY = "-"; CODE_SIGN_STYLE = Manual; ENABLE_TESTING_SEARCH_PATHS = YES; FRAMEWORK_SEARCH_PATHS = ("$(inherited)","$(PLATFORM_DIR)/Developer/Library/Frameworks"); OTHER_LDFLAGS = ("$(inherited)","-framework",XCTest);};};
 A0000000000000000000000D = {isa = PBXBuildFile; fileRef = A00000000000000000000007;};
 }; rootObject = A00000000000000000000001; }
''')
    scheme=project/'xcshareddata/xcschemes';scheme.mkdir(parents=True,exist_ok=True)
    (scheme/'PresentationUITests.xcscheme').write_text('''<?xml version="1.0" encoding="UTF-8"?>
<Scheme LastUpgradeVersion="2600" version="1.7"><BuildAction parallelizeBuildables="NO" buildImplicitDependencies="YES"><BuildActionEntries><BuildActionEntry buildForTesting="YES" buildForRunning="NO" buildForProfiling="NO" buildForArchiving="NO" buildForAnalyzing="YES"><BuildableReference BuildableIdentifier="primary" BlueprintIdentifier="A00000000000000000000005" BuildableName="PresentationUITests.xctest" BlueprintName="PresentationUITests" ReferencedContainer="container:PresentationUITests.xcodeproj"/></BuildActionEntry></BuildActionEntries></BuildAction><TestAction buildConfiguration="Debug" selectedDebuggerIdentifier="Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier="Xcode.IDEFoundation.Launcher.LLDB" shouldUseLaunchSchemeArgsEnv="YES"><Testables><TestableReference skipped="NO" parallelizable="NO"><BuildableReference BuildableIdentifier="primary" BlueprintIdentifier="A00000000000000000000005" BuildableName="PresentationUITests.xctest" BlueprintName="PresentationUITests" ReferencedContainer="container:PresentationUITests.xcodeproj"/></TestableReference></Testables></TestAction></Scheme>''')
    command=['xcodebuild','-project',str(project),'-scheme','PresentationUITests','-destination','generic/platform=iOS Simulator','-derivedDataPath',str(derived),'build-for-testing']
else:
    if not args.udid:p.error('--udid is required for runtime')
    runs=list((derived/'Build/Products').glob('*.xctestrun'))
    if len(runs)!=1:raise SystemExit('Expected one retained XCTest run manifest; build first')
    command=['xcodebuild','test-without-building','-xctestrun',str(runs[0]),'-destination','id='+args.udid,'-parallel-testing-enabled','NO','-maximum-concurrent-test-simulator-destinations','1']
run=output/(('build-' if args.build_only else 'runtime-')+str(time.time_ns()));run.mkdir()
command+=['-resultBundlePath',str(run/'result.xcresult')]
receipt={'command':command,'started':time.time(),'mode':'build' if args.build_only else 'runtime'}
process=None
owned_paths=[]
def process_rows():
    result=subprocess.check_output(['ps','-axo','pid=,pgid=,comm='],text=True)
    return [parts for line in result.splitlines() if len(parts:=line.strip().split(None,2))==3]
try:
    with (run/'output.log').open('w') as log:
        process=subprocess.Popen(command,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
        receipt['process_group']=process.pid
        try:receipt['returncode']=process.wait(timeout=180)
        except subprocess.TimeoutExpired:
            receipt['returncode']=124;receipt['timed_out']=True
            os.killpg(process.pid,signal.SIGTERM)
            try:process.wait(timeout=5)
            except subprocess.TimeoutExpired:os.killpg(process.pid,signal.SIGKILL);process.wait(timeout=5)
finally:
    if not args.build_only:
        bundles=['dev.eidos.dialoglab','dev.eidos.menulab']
        for info in (derived/'Build/Products').glob('*/*.app/Info.plist'):
            with info.open('rb') as file:metadata=plistlib.load(file)
            identifier=metadata.get('CFBundleIdentifier','')
            if identifier.startswith('dev.eidos.presentationtests.') and identifier.endswith('xctrunner'):bundles.append(identifier)
        receipt['terminated_bundles']=list(dict.fromkeys(bundles))
        for identifier in receipt['terminated_bundles']:
            container=subprocess.run(['xcrun','simctl','get_app_container',args.udid,identifier,'app'],capture_output=True,text=True)
            if container.returncode==0:
                bundle=Path(container.stdout.strip())
                with (bundle/'Info.plist').open('rb') as file:metadata=plistlib.load(file)
                owned_paths.append(str(bundle/metadata['CFBundleExecutable']))
            subprocess.run(['xcrun','simctl','terminate',args.udid,identifier],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    if process is not None:
        members=[row for row in process_rows() if row[1]==str(process.pid)]
        if members:
            try:os.killpg(process.pid,signal.SIGTERM)
            except ProcessLookupError:pass
    receipt['retirement']=[]
    for _ in range(2):
        time.sleep(.5);rows=process_rows()
        receipt['retirement'].append({'time':time.time(),'owned_processes':[row for row in rows if row[2] in owned_paths or process is not None and row[1]==str(process.pid)]})
    if any(row['owned_processes'] for row in receipt['retirement']):receipt['returncode']=receipt.get('returncode') or 1
    receipt['ended']=time.time();(run/'terminal.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt,indent=2))
raise SystemExit(receipt.get('returncode',1))
