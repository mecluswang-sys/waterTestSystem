using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Reflection;
using System.Xml;
using Siemens.Engineering.SW;
using Siemens.Engineering.SW.Blocks;
using System.Runtime.CompilerServices;
using Siemens.Engineering;
using Siemens.Engineering.HW;
using Siemens.Engineering.HW.Features;
using Siemens.Engineering.Compiler;
using Siemens.Engineering.HmiUnified;
using Siemens.Engineering.HmiUnified.HmiTags;
using Siemens.Engineering.HmiUnified.UI.Screens;
using Siemens.Engineering.HmiUnified.UI.Widgets;
using Siemens.Engineering.HmiUnified.UI.Dynamization;
using Siemens.Engineering.HmiUnified.UI.Enum;

internal static class Dn25Panel
{
    const string Prefix = "WTS_DN25_Auto_";
    const int Width = 480, Height = 248;
    static readonly string[] Fields = { "Start", "Abort", "Confirm", "State", "SubStep", "WaitReason", "FirstFault", "Result", "SafeToRemove" };
    static readonly Dictionary<string,KeyValuePair<string,string>> ApprovedRequestGates = new Dictionary<string,KeyValuePair<string,string>>();
    static readonly string[] Captions = { "启动（已锁定）", "中止（已锁定）", "确认（已锁定）", "运行状态", "当前子步", "等待原因码", "首故障码", "测试结果码", "可拆卸反馈（非操作许可）" };

    static int Main(string[] args)
    {
        try
        {
            string api = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), @"Siemens\Automation\Portal V20\PublicAPI\V20");
            AppDomain.CurrentDomain.AssemblyResolve += delegate(object sender, ResolveEventArgs eventArgs) {
                string name = new AssemblyName(eventArgs.Name).Name;
                return name == "Siemens.Engineering" || name == "Siemens.Engineering.Hmi" ? Assembly.LoadFrom(Path.Combine(api, name + ".dll")) : null;
            };
            if (args.Length == 1 && args[0] == "--verify") { Verify(); return 0; }
            if (args.Length == 3 && new[]{"--attach","--repair","--inspect-requests","--requests"}.Contains(args[0])) { AttachPanel(int.Parse(args[1]), Path.GetFullPath(args[2]), args[0]); return 0; }
            if (args.Length == 2 && args[0] == "--restore") { Restore(args[1]); return 0; }
            if (args.Length != 7 || args[0] != "--stage") throw new ArgumentException("Use Invoke-Dn25Panel.ps1 (or --verify without a project).");
            string staged = Stage(args[1], args[2]);
            Apply(staged, args[3], args[4], args[5], args[6]);
            Console.WriteLine("Saved: " + staged);
            return 0;
        }
        catch (Exception error) { Console.Error.WriteLine(error.ToString()); return 1; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static void Restore(string input)
    {
        var archive = new FileInfo(Path.GetFullPath(input));
        if (!archive.Exists || archive.Length == 0) throw new IOException("Empty or missing archive");
        var directory = archive.Directory.CreateSubdirectory("restore-" + Guid.NewGuid().ToString("N"));
        if (archive.Extension == "") archive = archive.CopyTo(Path.Combine(directory.FullName, "DN25.zap20"), false);
        using (var portal = new TiaPortal(TiaPortalMode.WithoutUserInterface)) {
            Console.WriteLine("RESTORE TIA PID=" + portal.GetCurrentProcess().Id);
            var source = new FileInfo(Path.GetFullPath(archive.FullName));
            var target = new DirectoryInfo(Path.GetFullPath(directory.FullName) + Path.DirectorySeparatorChar);
            Console.WriteLine("RETRIEVE " + source.FullName + " -> " + target.FullName);
            var project = portal.Projects.Retrieve(source, target);
            Console.WriteLine("RESTORED " + project.Path.FullName);
            project.Close();
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static void Verify()
    {
        Console.WriteLine(typeof(TiaPortal).Assembly.Location);
        Console.WriteLine(typeof(Siemens.Engineering.Hmi.ConstValue).Assembly.Location);
        Console.WriteLine("Unified button: " + typeof(HmiButton).AssemblyQualifiedName);
        Console.WriteLine("Read-only verification; no Portal session.");
    }

    static void RejectLink(string path)
    {
        if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0) throw new IOException("Reparse point: " + path);
    }

    static void CopyTree(DirectoryInfo source, DirectoryInfo destination)
    {
        RejectLink(source.FullName);
        foreach (var item in source.EnumerateFileSystemInfos()) {
            RejectLink(item.FullName);
            var directory = item as DirectoryInfo;
            if (directory != null) CopyTree(directory, destination.CreateSubdirectory(item.Name));
            else File.Copy(item.FullName, Path.Combine(destination.FullName, item.Name), false);
        }
    }

    static string Stage(string input, string outputParent)
    {
        var project = new FileInfo(Path.GetFullPath(input));
        if (!project.Exists || !project.Extension.Equals(".ap20", StringComparison.OrdinalIgnoreCase)) throw new IOException("Expected closed .ap20 copy");
        var source = project.Directory;
        var parent = new DirectoryInfo(Path.GetFullPath(outputParent));
        if (!parent.Exists) throw new DirectoryNotFoundException(parent.FullName);
        foreach (var root in new[]{source,parent}) for(var current=root;current!=null;current=current.Parent) RejectLink(current.FullName);
        for(var current=parent;current!=null;current=current.Parent)
            if (String.Equals(current.FullName,source.FullName,StringComparison.OrdinalIgnoreCase) || current.EnumerateFiles("*.ap20").Any()) throw new IOException("Output must be outside any project tree");
        var destination = parent.CreateSubdirectory("DN25-" + Guid.NewGuid().ToString("N"));
        Console.WriteLine("Staging (discard this directory on failure): " + destination.FullName);
        CopyTree(source, destination);
        return Path.Combine(destination.FullName,project.Name);
    }

    static IEnumerable<DeviceItem> Walk(DeviceItemComposition items)
    {
        foreach(var item in items) { yield return item; foreach(var child in Walk(item.DeviceItems)) yield return child; }
    }

    static void Caption(MultilingualText text, string value)
    {
        if (!text.Items.Any()) throw new InvalidOperationException("No editable text language");
        foreach(var item in text.Items) item.Text="<body><p>"+System.Security.SecurityElement.Escape(value)+"</p></body>";
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static void CheckFields(Project project, string path)
    {
        var plc = Walk(FindDevice(project,"S7-1200 station_1").DeviceItems).Select(item => item.GetService<SoftwareContainer>()).Where(container => container != null).Select(container => container.Software).OfType<PlcSoftware>().Single(software => software.Name == "PLC_1");
        var db = FindBlock(plc.BlockGroup,"DB_WTS_DN25_AutoTest") as InstanceDB;
        if (db == null || db.Number != 56 || db.InstanceOfName != "FB_WTS_DN25_AutoTest") throw new InvalidOperationException("DB56 instance mismatch");
        var fb = FindBlock(plc.BlockGroup,db.InstanceOfName) as FB;
        var xmlFile = new FileInfo(Path.Combine(Path.GetDirectoryName(Path.GetDirectoryName(path)), Guid.NewGuid()+"-interface.xml"));
        fb.Export(xmlFile,ExportOptions.WithDefaults);
        var xml = new XmlDocument { XmlResolver = null }; xml.Load(xmlFile.FullName);
        for(int index=0; index<Fields.Length; index++) {
            var section = index < 3 ? "Input" : "Output";
            var member = xml.SelectSingleNode("//*[local-name()='Interface']/*[local-name()='Sections']/*[local-name()='Section' and @Name='"+section+"']/*[local-name()='Member' and @Name='"+Fields[index]+"']");
            var type = index < 3 || index == 8 ? "Bool" : "Int";
            if (member == null || member.Attributes["Datatype"].Value != type) throw new InvalidOperationException("DB56 field mismatch: "+Fields[index]);
            Console.WriteLine("DB56 " + section + " " + Fields[index] + ": " + type);
        }
    }

    static PlcBlock FindBlock(PlcBlockGroup group,string name) { return group.Blocks.Find(name) ?? group.Groups.Select(child=>FindBlock(child,name)).FirstOrDefault(block=>block!=null); }

    static IEnumerable<Device> Devices(DeviceUserGroup group) { return group.Devices.Concat(group.Groups.SelectMany(child=>Devices(child))); }
    static Device FindDevice(Project project,string name) { return project.Devices.Concat(project.UngroupedDevicesGroup.Devices).Concat(project.DeviceGroups.SelectMany(group=>Devices(group))).Single(device=>device.Name==name); }

    static void Navigate(HmiScreen source,HmiScreen destination,int left,int top,string caption)
    {
        var button=source.ScreenItems.Create<HmiButton>(Prefix+"Navigate");
        button.Left=left; button.Top=top; button.Width=200; button.Height=42; Caption(button.Text,caption);
        button.EventHandlers.Create(HmiButtonEventType.Tapped).Script.ScriptCode="HMIRuntime.UI.SysFct.ChangeScreen(\""+destination.Name+"\", \"/\");";
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static void AttachPanel(int pid,string expected,string operation)
    {
        var processes=TiaPortal.GetProcesses();
        var target=processes.Single(process=>(operation=="--requests" || process.Id==pid) && process.ProjectPath!=null && String.Equals(process.ProjectPath.FullName,expected,StringComparison.OrdinalIgnoreCase));
        Console.WriteLine("ATTACH PID="+target.Id+" requested="+pid+" expected="+expected);
        using(var portal=target.Attach()) {
            var project=portal.Projects.Single(candidate=>String.Equals(candidate.Path.FullName,expected,StringComparison.OrdinalIgnoreCase));
            Console.WriteLine("PROJECT "+project.Path.FullName);
            using(var access=portal.ExclusiveAccess("DN25 HMI only")) {
                var hmi=Walk(FindDevice(project,"DN25").DeviceItems).Select(item=>item.GetService<SoftwareContainer>()).Where(container=>container!=null).Select(container=>container.Software).OfType<HmiSoftware>().Single();
                var connection=hmi.Connections.Single(link=>link.Partner=="PLC_1" && link.Station=="S7-1200 station_1" && link.CommunicationDriver=="SIMATIC S7 1200/1500").Name;
                var evidence=hmi.Tags.First(tag=>tag.Connection==connection && tag.AccessMode==HmiAccessMode.SymbolicAccess && !String.IsNullOrWhiteSpace(tag.PlcTag));
                Console.WriteLine("LINK "+connection+" via "+evidence.Name+" -> "+evidence.PlcTag);
                var main=hmi.Screens.Single(screen=>screen.ScreenItems.OfType<HmiButton>().Any(button=>button.Name=="按钮_打开"));
                Console.WriteLine("MAIN {0} {1}x{2}",main.Name,main.Width,main.Height);
                foreach(IEngineeringObject item in main.ScreenItems) {
                    var geometry=new[]{"Left","Top","Width","Height","Radius","CenterX","CenterY","RotationAngle"};
                    if(!item.GetAttributeInfos().Any(info=>info.Name=="Left") || Convert.ToInt32(item.GetAttribute("Left"))<640 || Convert.ToInt32(item.GetAttribute("Top"))<480) continue;
                    var label=item as HmiLabel; var button=item as HmiButton;
                    var text=item.GetType().GetProperties().Where(prop=>prop.PropertyType==typeof(MultilingualText) && prop.Name=="Text").Select(prop=>(MultilingualText)prop.GetValue(item,null)).FirstOrDefault();
                    if(button!=null) Console.WriteLine("BUTTON enabled={0} events={1} dynamics={2}",button.Enabled,button.EventHandlers.Count(),button.Dynamizations.Count());
                    Console.WriteLine("ITEM {0} {1} {2} {3}",item.GetAttribute("Name"),item.GetType().Name,String.Join(" ",item.GetAttributeInfos().Where(info=>geometry.Contains(info.Name)).Select(info=>info.Name+"="+item.GetAttribute(info.Name))),text==null ? "" : String.Join(" ",text.Items.Select(entry=>entry.Text)));
                }
                var legacy=hmi.Screens.Find("DN25自动测试");
                foreach(var field in Fields) { var tag=hmi.Tags.Find(Prefix+field); Console.WriteLine("TAG "+field+" "+(tag==null ? "absent" : tag.Connection+" "+tag.PlcTag+" "+tag.DataType)); }
                Console.WriteLine("LEGACY "+(legacy==null ? "absent" : String.Join(",",legacy.ScreenItems.Select(item=>item.Name))));
                if(connection!=(operation=="--requests"?"HMI_连接_25":"HMI_连接_2") || main.Name!="主画面") throw new InvalidOperationException("Unexpected HMI target");
                var buttonNames=new[]{"按钮_3","按钮_2","按钮_1"};
                var xs=new[]{946,782,1160,946,782,1160}; var ys=new[]{550,550,550,590,590,590};
                var lx=new[]{851,0,1016,851,0,1016};
                var buttons=buttonNames.Select(name=>main.ScreenItems.OfType<HmiButton>().Single(item=>item.Name==name)).ToArray();
                if(operation=="--requests") {
                    foreach(var button in buttons) {
                        Console.WriteLine("EXISTING {0} Authorization=[{1}] VisualizeQuality={2}",button.Name,button.GetAttribute("Authorization"),button.GetAttribute("VisualizeQuality"));
                        foreach(var handler in button.EventHandlers) Console.WriteLine("EXISTING EVENT {0} {1}: {2}",button.Name,handler.EventType,handler.Script.ScriptCode);
                    }
                    if(buttons.Any(button=>button.EventHandlers.Any())) throw new InvalidOperationException("Existing event retained; no transaction started");
                    CheckFields(project,expected);
                    BindRequests(access,project,hmi,main,buttonNames,connection);
                    return;
                }
                if(operation=="--inspect-requests") {
                    foreach(var button in buttons) if(button.Enabled || button.EventHandlers.Any()) throw new InvalidOperationException("Probe requires disabled buttons with no events");
                    using(var tx=access.Transaction(project,"Inspect DN25 event interface; rollback")) {
                        foreach(var kind in new[]{HmiButtonEventType.Down,HmiButtonEventType.Up}) {
                            var handler=buttons[0].EventHandlers.Create(kind);
                            foreach(IEngineeringObject obj in new IEngineeringObject[]{handler,(IEngineeringObject)handler.Script}) Console.WriteLine("PROBE {0} {1}: attributes=[{2}] compositions=[{3}] invocations=[{4}]",kind,obj.GetType().Name,String.Join(",",obj.GetAttributeInfos().Select(info=>info.Name)),String.Join(",",obj.GetCompositionInfos().Select(info=>info.Name)),String.Join(",",obj.GetInvocationInfos().Select(info=>info.Name)));
                        }
                    }
                    foreach(var name in buttonNames) {
                        var button=hmi.Screens.Find(main.Name).ScreenItems.OfType<HmiButton>().Single(item=>item.Name==name);
                        if(button.Enabled || button.EventHandlers.Any()) throw new InvalidOperationException("Rollback mismatch: "+name);
                        Console.WriteLine("ROLLBACK {0} Enabled={1} events={2} Authorization={3} VisualizeQuality={4}",name,button.Enabled,button.EventHandlers.Count(),button.GetAttribute("Authorization"),button.GetAttribute("VisualizeQuality"));
                    }
                    var compiler=Walk(FindDevice(project,"DN25").DeviceItems).Select(item=>item.GetService<ICompilable>()).FirstOrDefault(service=>service!=null);
                    if(compiler==null) { Console.WriteLine("BASELINE HMI compile unavailable on DN25 software and device items; no changes committed."); return; }
                    var result=compiler.Compile();
                    Console.WriteLine("BASELINE HMI compile: {0}, errors={1}, warnings={2}",result.State,result.ErrorCount,result.WarningCount);
                    if(result.ErrorCount!=0) throw new InvalidOperationException("Baseline HMI compile failed");
                    return;
                }
                if(operation=="--repair") {
                    var names=Fields.Select(field=>hmi.Tags.Single(tag=>tag.Connection==connection && tag.PlcTag=="DB_WTS_DN25_AutoTest."+field).Name).ToArray();
                    var pages=hmi.Screens.Select(screen=>screen.Name).OrderBy(name=>name).ToArray();
                    Func<HmiButton[],string[]> appearance=items=>items.Select(button=>String.Join("|",new[]{"Left","Top","Width","Height","BorderWidth","BorderColor","BackColor","ForeColor"}.Where(key=>button.GetAttributeInfos().Any(info=>info.Name==key)).Select(key=>key+"="+button.GetAttribute(key)).Concat(button.Text.Items.Select(entry=>entry.Text)))).ToArray();
                    var before=appearance(buttons);
                    Action read=delegate {
                        var current=hmi.Screens.Find(main.Name);
                        var items=buttonNames.Select(name=>current.ScreenItems.OfType<HmiButton>().Single(button=>button.Name==name)).ToArray();
                        if(!pages.SequenceEqual(hmi.Screens.Select(screen=>screen.Name).OrderBy(name=>name)) || !before.SequenceEqual(appearance(items))) throw new InvalidOperationException("Page or button appearance changed");
                        VerifyMain(current,items,hmi,connection,names);
                    };
                    using(var tx=access.Transaction(project,"Remove three DN25 button border bindings")) {
                        VerifyMain(main,buttons,hmi,connection,names,true);
                        foreach(var button in buttons) button.Dynamizations.Single().Delete();
                        read(); tx.CommitOnDispose();
                    }
                    Console.WriteLine("COMMITTED"); read(); Console.WriteLine("PAGES unchanged: "+String.Join(",",pages)); return;
                }
                string[] expectedText={"开始测试","中止","确认"};
                for(int index=0;index<3;index++) if(!buttons[index].Text.Items.Any(entry=>entry.Text.Contains(">"+expectedText[index]+"<")) || buttons[index].EventHandlers.Any() || buttons[index].Dynamizations.Any()) throw new InvalidOperationException("Unexpected button behavior: "+buttonNames[index]);
                var frame=main.ScreenItems.OfType<Siemens.Engineering.HmiUnified.UI.Shapes.HmiRectangle>().Single(item=>item.Name=="矩形_3" && item.Left==640 && item.Top==480 && item.Width==640 && item.Height==319);
                foreach(IEngineeringObject item in main.ScreenItems) {
                    string name=(string)item.GetAttribute("Name");
                    if(name==frame.Name) continue;
                    bool circle=item.GetAttributeInfos().Any(info=>info.Name=="CenterX") && !item.GetAttributeInfos().Any(info=>info.Name=="Left");
                    Func<string,int> number=key=>Convert.ToInt32(item.GetAttribute(key));
                    int radius=circle?number("Radius"):0, x=circle?number("CenterX")-radius:number("Left"), y=circle?number("CenterY")-radius:number("Top"), w=circle?2*radius:number("Width"), h=circle?2*radius:number("Height");
                    if(name=="矩形_1" && item is Siemens.Engineering.HmiUnified.UI.Shapes.HmiRectangle && x<=0 && y<=0 && x+w>=main.Width && y+h>=main.Height) continue;
                    if(number("RotationAngle")!=0) throw new InvalidOperationException("Unknown rotated geometry: "+name);
                    for(int index=0;index<6;index++) if(x<xs[index]+64 && x+Math.Max(1,w)>(lx[index]==0?xs[index]:lx[index]) && y<ys[index]+34 && y+Math.Max(1,h)>ys[index]) throw new InvalidOperationException("Occupied: "+name);
                }
                var tagNames=new string[9];
                using(var tx=access.Transaction(project,"Migrate DN25 read-only panel to main")) {
                    var nav=main.ScreenItems.OfType<HmiButton>().SingleOrDefault(item=>item.Name==Prefix+"Navigate");
                    if(legacy!=null || nav!=null) {
                        if(legacy==null || nav==null || legacy.EventHandlers.Any() || legacy.ScreenItems.Count()!=16) throw new InvalidOperationException("Unverified legacy objects");
                        ReadBack(hmi,main.Name,connection);
                        if(Fields.Skip(3).Any(field=>!legacy.ScreenItems.Any(item=>item.Name==Prefix+field+"_Label"))) throw new InvalidOperationException("Legacy label mismatch");
                        nav.Delete(); legacy.Delete();
                    }
                    for(int index=0;index<9;index++) {
                        string field=Fields[index], symbol="DB_WTS_DN25_AutoTest."+field, type=index<3 || index==8 ? "Bool" : "Int";
                        var tag=hmi.Tags.Find(Prefix+field) ?? hmi.Tags.SingleOrDefault(candidate=>candidate.Connection==connection && candidate.PlcTag==symbol);
                        if(tag==null) {
                            var table=hmi.TagTables.Find("WTS_DN25_Auto") ?? hmi.TagTables.Create("WTS_DN25_Auto");
                            tag=hmi.Tags.Create(Prefix+field,table.Name); tag.DataType=type; tag.Connection=connection; tag.AccessMode=HmiAccessMode.SymbolicAccess; tag.PlcTag=symbol;
                        }
                        if(tag.Connection!=connection || tag.PlcTag!=symbol || tag.DataType!=type || tag.AccessMode!=HmiAccessMode.SymbolicAccess) throw new InvalidOperationException("Unexpected tag: "+tag.Name);
                        tagNames[index]=tag.Name;
                        if(index<3) {
                            var button=buttons[index]; button.Enabled=false;
                        } else {
                            int slot=index-3;
                            if(lx[slot]!=0) {
                                var caption=main.ScreenItems.Create<Siemens.Engineering.HmiUnified.UI.Shapes.HmiText>(Prefix+field+"_Label");
                                caption.Left=lx[slot]; caption.Top=ys[slot]; caption.Width=checked((uint)(xs[slot]-lx[slot]-2)); caption.Height=34; Caption(caption.Text,Captions[index]);
                            }
                            var value=main.ScreenItems.Create<HmiIOField>(Prefix+field+"_Value"); value.Left=xs[slot]; value.Top=ys[slot]; value.Width=64; value.Height=34; value.IOFieldType=HmiIOFieldType.Output;
                            var feedback=value.Dynamizations.Create<TagDynamization>("ProcessValue"); feedback.Tag=tag.Name; feedback.ReadOnly=true;
                        }
                    }
                    VerifyMain(main,buttons,hmi,connection,tagNames);
                    tx.CommitOnDispose();
                }
                Console.WriteLine("COMMITTED"); VerifyMain(main,buttons,hmi,connection,tagNames);
            }
        }
    }

    static void BindRequests(ExclusiveAccess access,Project project,HmiSoftware hmi,HmiScreen main,string[] names,string connection)
    {
        var captions=new[]{"开始测试","中止","确认"};
        Func<int,HmiButton> find=index=>hmi.Screens.Find(main.Name).ScreenItems.OfType<HmiButton>().Single(item=>item.Name==names[index]);
        Func<int,string> script=index=>"Tags('"+Prefix+Fields[index]+"').Write(true);";
        var auth=new object[names.Length];
        var quality=new object[names.Length];
        for(int index=0;index<names.Length;index++) {
            var button=find(index); var tag=hmi.Tags.Find(Prefix+Fields[index]);
            if(tag==null || tag.Connection!=connection || tag.AccessMode!=HmiAccessMode.SymbolicAccess || tag.PlcTag!="DB_WTS_DN25_AutoTest."+Fields[index] || tag.DataType!="Bool") throw new InvalidOperationException("Tag mismatch: "+Fields[index]);
            if(button.Enabled || button.EventHandlers.Any() || button.Left<640 || button.Top<480 || !button.Text.Items.Any(entry=>entry.Text.Contains(">"+captions[index]+"<"))) throw new InvalidOperationException("Changed button: "+button.Name);
            auth[index]=button.GetAttribute("Authorization"); quality[index]=button.GetAttribute("VisualizeQuality");
            Console.WriteLine("BASE {0}: tag={1} -> {2}/{3}, Authorization=[{4}], VisualizeQuality={5}, dynamics=[{6}]",button.Name,tag.Name,connection,tag.PlcTag,auth[index],quality[index],String.Join(",",button.Dynamizations.Select(binding=>binding.PropertyName)));
        }
        Action verify=delegate {
            for(int index=0;index<names.Length;index++) {
                var button=find(index); var handler=button.EventHandlers.Single();
                if(!button.Enabled || handler.EventType!=HmiButtonEventType.Down || handler.Script.ScriptCode.Trim()!=script(index) || !Object.Equals(auth[index],button.GetAttribute("Authorization")) || !Object.Equals(quality[index],button.GetAttribute("VisualizeQuality"))) throw new InvalidOperationException("Readback mismatch: "+button.Name);
                Console.WriteLine("READ {0} Enabled=true Down: {1}",button.Name,handler.Script.ScriptCode);
            }
        };
        try {
            using(var tx=access.Transaction(project,"Bind DN25 main button Down requests")) {
                for(int index=0;index<names.Length;index++) {
                    var button=find(index); button.EventHandlers.Create(HmiButtonEventType.Down).Script.ScriptCode=script(index); button.Enabled=true;
                }
                verify();
                for(int index=0;index<names.Length;index++) {
                    KeyValuePair<string,string> gate;
                    var binding=find(index).Dynamizations.OfType<TagDynamization>().SingleOrDefault(item=>item.PropertyName=="Enabled");
                    if(!ApprovedRequestGates.TryGetValue(names[index],out gate) || String.IsNullOrWhiteSpace(gate.Key) || String.IsNullOrWhiteSpace(gate.Value) || Convert.ToString(auth[index])!=gate.Key || binding==null || binding.Tag!=gate.Value || !binding.ReadOnly) throw new InvalidOperationException("No verified existing authorization and Enabled permit binding: "+names[index]);
                }
                tx.CommitOnDispose();
            }
        } catch {
            foreach(var index in Enumerable.Range(0,names.Length)) Console.WriteLine("AFTER FAILURE {0}: Enabled={1}, events={2}",names[index],find(index).Enabled,find(index).EventHandlers.Count());
            throw;
        }
        verify(); Console.WriteLine("Committed in open session only; no project save.");
    }

    static void VerifyMain(HmiScreen main,HmiButton[] buttons,HmiSoftware hmi,string connection,string[] names,bool expectOldBorders=false)
    {
        foreach(var field in Fields) {
            int index=Array.IndexOf(Fields,field); var button=index<3?buttons[index]:null;
            var value=button==null?main.ScreenItems.OfType<HmiIOField>().Single(item=>item.Name==Prefix+field+"_Value"):null;
            var tag=hmi.Tags.Find(names[index]);
            if(tag==null || tag.Connection!=connection || tag.PlcTag!="DB_WTS_DN25_AutoTest."+field || tag.AccessMode!=HmiAccessMode.SymbolicAccess || tag.DataType!=(index<3 || index==8?"Bool":"Int")) throw new InvalidOperationException("Tag mismatch: "+field);
            if(button!=null) {
                if(button.Enabled || button.EventHandlers.Any() || button.Dynamizations.Count()!=(expectOldBorders?1:0)) throw new InvalidOperationException("Unexpected button behavior: "+button.Name);
                Console.WriteLine("BUTTON {0} ({1},{2}) disabled events=0 dynamics={3} tag={4}",button.Name,button.Left,button.Top,button.Dynamizations.Count(),tag.Name);
                if(!expectOldBorders) continue;
            } else if(value.IOFieldType!=HmiIOFieldType.Output) throw new InvalidOperationException("Not output: "+field);
            var binding=(button!=null?button.Dynamizations:value.Dynamizations).Single() as TagDynamization;
            if(binding==null || binding.PropertyName!=(button!=null?"BorderWidth":"ProcessValue") || !binding.ReadOnly || binding.Tag!=tag.Name) throw new InvalidOperationException("Readback mismatch: "+field);
            Console.WriteLine("READ {0} ({1},{2}) {3} -> {4} / {5}",field,button!=null?button.Left:value.Left,button!=null?button.Top:value.Top,binding.Tag,tag.Connection,tag.PlcTag);
        }
    }

    static void ReadBack(HmiSoftware hmi,string mainName,string connection)
    {
        var screen=hmi.Screens.Find("DN25自动测试"); var main=hmi.Screens.Find(mainName);
        foreach(var source in new[]{main,screen}) {
            var nav=source.ScreenItems.OfType<HmiButton>().Single(button=>button.Name==Prefix+"Navigate");
            string dest=source.Name==mainName ? screen.Name : mainName;
            if(!nav.EventHandlers.Single().Script.ScriptCode.Contains("ChangeScreen(\""+dest+"\"")) throw new InvalidOperationException("Navigation mismatch");
        }
        foreach(string field in Fields) {
            var tag=hmi.Tags.Find(Prefix+field);
            if(tag.Connection!=connection || tag.PlcTag!="DB_WTS_DN25_AutoTest."+field || tag.AccessMode!=HmiAccessMode.SymbolicAccess) throw new InvalidOperationException("Tag mismatch: "+field);
            if(Array.IndexOf(Fields,field)<3) {
                var button=screen.ScreenItems.OfType<HmiButton>().Single(item=>item.Name==Prefix+field);
                if(button.Enabled || button.EventHandlers.Any()) throw new InvalidOperationException("Button unlocked");
            } else {
                var value=screen.ScreenItems.OfType<HmiIOField>().Single(item=>item.Name==Prefix+field+"_Value");
                var binding=value.Dynamizations.OfType<TagDynamization>().Single();
                if(value.IOFieldType!=HmiIOFieldType.Output || !binding.ReadOnly || binding.Tag!=tag.Name) throw new InvalidOperationException("Binding mismatch: "+field);
            }
        }
        Console.WriteLine("READBACK "+screen.Name+" items="+screen.ScreenItems.Count()+" mainEntry=1 locked=3 outputs=6 tags=9");
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static void Apply(string path,string device,string screenPath,string connection,string position)
    {
        var coords=position.Split(',');
        if(coords.Length!=2) throw new ArgumentException("Expected X,Y");
        int left=int.Parse(coords[0],CultureInfo.InvariantCulture), top=int.Parse(coords[1],CultureInfo.InvariantCulture);
        using(var portal=new TiaPortal(TiaPortalMode.WithoutUserInterface)) {
            var project=portal.Projects.Open(new FileInfo(path));
            Console.WriteLine("BUILD TIA PID=" + portal.GetCurrentProcess().Id);
            var target=FindDevice(project,device);
            var station=Walk(target.DeviceItems).Select(item=>new { Item=item, Container=item.GetService<SoftwareContainer>() }).Single(pair=>pair.Container!=null && pair.Container.Software is HmiSoftware);
            var hmi=(HmiSoftware)station.Container.Software;
            var link=hmi.Connections.Single(candidate=>candidate.Partner=="PLC_1" && candidate.Station=="S7-1200 station_1" && candidate.CommunicationDriver=="SIMATIC S7 1200/1500");
            if(device!="DN25" || link.Name!=connection || !hmi.Tags.Any(tag=>tag.Connection==connection && tag.AccessMode==HmiAccessMode.SymbolicAccess)) throw new ArgumentException("Connection evidence mismatch");
            CheckFields(project,path);
            var names=screenPath.Split('/');
            var screens=hmi.Screens; var groups=hmi.ScreenGroups;
            foreach(var name in names.Take(names.Length-1)) { var group=groups.Find(name); if(group==null) throw new ArgumentException("Unknown screen group: "+name); screens=group.Screens; groups=group.Groups; }
            var screen=screens.Find(names.Last());
            bool separate=left==-1 && top==-1;
            if(separate) {left=500; top=9;}
            if(screen==null || left<0 || top<0 || (long)left+(separate?200:Width)>screen.Width || (long)top+(separate?42:Height)>screen.Height) throw new ArgumentException("Missing screen or region outside canvas");
            CheckRegion(screen,left,top,separate);
            if(hmi.TagTables.Find("WTS_DN25_Auto")!=null || Fields.Any(field=>hmi.Tags.Find(Prefix+field)!=null)) throw new InvalidOperationException("Panel tags already exist");
            using(var access=portal.ExclusiveAccess("DN25 panel on isolated stage")) using(var tx=access.Transaction(project,"Append locked DN25 panel")) {
                if(separate) {
                    var main=screen; screen=screens.Create("DN25自动测试"); screen.Width=main.Width; screen.Height=main.Height;
                    Navigate(main,screen,left,top,"DN25 自动测试"); Navigate(screen,main,32,12,"返回主画面"); left=32; top=96;
                }
                Populate(hmi,screen,connection,left,top,true);
                tx.CommitOnDispose();
            }
            var compiler=station.Item.GetService<ICompilable>();
            if(compiler==null) throw new InvalidOperationException("No HMI compiler service; discard stage and verify device support in TIA.");
            var result=compiler.Compile();
            Console.WriteLine("Device item compile: {0}, errors={1}, warnings={2}",result.State,result.ErrorCount,result.WarningCount);
            foreach(var message in result.Messages) Console.WriteLine("{0}: {1}",message.Path,message.Description);
            if((result.State!=CompilerResultState.Success && result.State!=CompilerResultState.Information) || result.ErrorCount!=0 || result.WarningCount!=0) throw new InvalidOperationException("HMI compilation not clean; not saving.");
            project.Save(); project.Close();
        }
    }

    static void CheckRegion(HmiScreen screen,int left,int top,bool separate)
    {
            foreach(IEngineeringObject existing in screen.ScreenItems) {
                string itemName=(string)existing.GetAttribute("Name");
                if(separate && (itemName=="矩形_1" || itemName=="矩形_顶部") && existing.GetType().Name=="HmiRectangle") continue;
                if(existing.GetAttributeInfos().Any(info=>info.Name=="Radius") && !existing.GetAttributeInfos().Any(info=>info.Name=="Left")) {
                    int radius=Convert.ToInt32(existing.GetAttribute("Radius")), cx=Convert.ToInt32(existing.GetAttribute("CenterX")), cy=Convert.ToInt32(existing.GetAttribute("CenterY"));
                    if(cx+radius<left || cy+radius<top || cx-radius>=left+(separate?200:Width) || cy-radius>=top+(separate?42:Height)) continue;
                    throw new InvalidOperationException("Occupied: "+itemName);
                }
                long x=Convert.ToInt64(existing.GetAttribute("Left")), y=Convert.ToInt64(existing.GetAttribute("Top"));
                long w=Convert.ToInt64(existing.GetAttribute("Width")), h=Convert.ToInt64(existing.GetAttribute("Height"));
                if(existing.GetAttributeInfos().Any(info=>info.Name=="RotationAngle") && Convert.ToDouble(existing.GetAttribute("RotationAngle"))!=0) throw new InvalidOperationException("Rotated item: verify clearance in editor");
                if(x<left+(separate?200:Width) && y<top+(separate?42:Height) && x+w>=left && y+h>=top) throw new InvalidOperationException("Region occupied: "+existing.GetAttribute("Name"));
            }
    }

    static void Populate(HmiSoftware hmi,HmiScreen screen,string connection,int left,int top,bool stageEvents)
    {
                var table=hmi.TagTables.Create("WTS_DN25_Auto");
                foreach(string field in Fields) {
                    bool bit=field=="SafeToRemove" || Array.IndexOf(Fields,field)<3;
                    var tag=hmi.Tags.Create(Prefix+field, table.Name);
                    tag.DataType=bit ? "Bool" : "Int";
                    tag.Connection=connection; tag.AccessMode=HmiAccessMode.SymbolicAccess; tag.PlcTag="DB_WTS_DN25_AutoTest."+field;
                }
                for(int index=0;index<3;index++) {
                    var button=screen.ScreenItems.Create<HmiButton>(Prefix+Fields[index]);
                    button.Left=left+index*160; button.Top=top; button.Width=156; button.Height=40; button.Enabled=false;
                    Caption(button.Text,Captions[index]);
                    if(!stageEvents) continue;
                    button.EventHandlers.Create(HmiButtonEventType.Down).Script.ScriptCode="Tags(\""+Prefix+Fields[index]+"\").Write(true);";
                    button.EventHandlers.Create(HmiButtonEventType.Up).Script.ScriptCode="Tags(\""+Prefix+Fields[index]+"\").Write(false);";
                }
                for(int index=3;index<Fields.Length;index++) {
                    string field=Fields[index]; int x=left+(index-3)%2*240, y=top+48+(index-3)/2*64;
                    if(stageEvents) {
                        var label=screen.ScreenItems.Create<HmiLabel>(Prefix+field+"_Label");
                        label.Left=x; label.Top=y; label.Width=236; label.Height=24; Caption(label.Text,Captions[index]);
                    } else {
                        var label=screen.ScreenItems.Create<HmiButton>(Prefix+field+"_Label");
                        label.Left=x; label.Top=y; label.Width=236; label.Height=24; label.Enabled=false; Caption(label.Text,Captions[index]);
                    }
                    var value=screen.ScreenItems.Create<HmiIOField>(Prefix+field+"_Value");
                    value.Left=x; value.Top=y+24; value.Width=236; value.Height=32; value.IOFieldType=HmiIOFieldType.Output;
                    var binding=value.Dynamizations.Create<TagDynamization>("ProcessValue"); binding.Tag=Prefix+field; binding.ReadOnly=true;
                }
    }
}