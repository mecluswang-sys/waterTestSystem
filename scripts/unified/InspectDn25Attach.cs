using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using Siemens.Engineering;
using Siemens.Engineering.HW;
using Siemens.Engineering.HW.Features;
using Siemens.Engineering.HmiUnified;
using Siemens.Engineering.SW;
using Siemens.Engineering.SW.Blocks;

internal static class InspectDn25Attach
{
    static int Main(string[] args)
    {
        AppDomain.CurrentDomain.AssemblyResolve += delegate(object sender, ResolveEventArgs request) {
            var name = new AssemblyName(request.Name).Name;
            var path = Path.Combine(@"C:\Program Files\Siemens\Automation\Portal V20\PublicAPI\V20", name + ".dll");
            return name.StartsWith("Siemens.Engineering", StringComparison.Ordinal) && File.Exists(path) ? Assembly.LoadFrom(path) : null;
        };
        try {
            if (args.Length != 2 && !(args.Length == 3 && args[2] == "--archive")) throw new ArgumentException("Expected: PID expected-project.ap20 [--archive]");
            Inspect(int.Parse(args[0]), Path.GetFullPath(args[1]), args.Length == 3);
            return 0;
        } catch (Exception error) { Console.Error.WriteLine(error.GetBaseException().Message); return 1; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static void Inspect(int pid, string expected, bool archive)
    {
        var target = TiaPortal.GetProcesses().Single(process => process.Id == pid);
        Console.WriteLine("ATTACH PID=" + pid);
        using (var portal = target.Attach()) {
            var project = portal.Projects.Single(candidate => String.Equals(candidate.Path.FullName, expected, StringComparison.OrdinalIgnoreCase));
            Console.WriteLine("PROJECT " + project.Path.FullName);
            var panel = DeviceByName(project, "DN25");
            var hmi = Software<HmiSoftware>(panel.DeviceItems).Single();
            var safeKeys = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "CommunicationDriver", "Driver", "Protocol", "Partner", "PartnerName", "PartnerDevice", "PartnerStation", "PartnerAddress", "Station", "PlcName", "Interface", "Address" };
            foreach (var connection in hmi.Connections) {
                Console.WriteLine("CONNECTION " + connection.Name);
                IEngineeringObject metadata = connection;
                foreach (var info in metadata.GetAttributeInfos()) {
                    Console.WriteLine("  ATTRIBUTE " + info.Name);
                    if (safeKeys.Contains(info.Name)) Console.WriteLine("    VALUE " + metadata.GetAttribute(info.Name));
                }
                var tags = hmi.Tags.Where(tag => tag.Connection == connection.Name).ToList();
                Console.WriteLine("  TAGS " + tags.Count);
                foreach (var mode in tags.GroupBy(tag => tag.AccessMode)) Console.WriteLine("    MODE " + mode.Key + " count=" + mode.Count());
                foreach (var tag in tags.Where(item => item.AccessMode.ToString() == "SymbolicAccess").Take(8)) Console.WriteLine("    SYMBOL " + tag.Name + " -> " + tag.PlcTag);
            }
            foreach (var screen in hmi.Screens) {
                Console.WriteLine("SCREEN {0} {1}x{2}", screen.Name, screen.Width, screen.Height);
                var button = screen.ScreenItems.OfType<Siemens.Engineering.HmiUnified.UI.Widgets.HmiButton>().FirstOrDefault(candidate => candidate.Name == "按钮_打开");
                if (button != null) foreach (var caption in button.Text.Items) Console.WriteLine("CAPTION_FORMAT " + caption.Text);
                foreach (IEngineeringObject item in screen.ScreenItems) {
                    var geometry = new[] { "Left", "Top", "Width", "Height", "CenterX", "CenterY", "Radius", "X1", "Y1", "X2", "Y2", "StartX", "StartY", "EndX", "EndY" };
                    Console.WriteLine("  ITEM {0} {1} {2}", item.GetAttribute("Name"), item.GetType().Name, String.Join(" ", item.GetAttributeInfos().Where(info => geometry.Contains(info.Name)).Select(info => info.Name + "=" + item.GetAttribute(info.Name))));
                }
            }
            Visit(hmi.ScreenGroups, "", group => group.Name, group => group.Groups, (group, prefix) => {
                foreach (var screen in group.Screens) Console.WriteLine("SCREEN " + prefix + screen.Name);
            });
            var station = DeviceByName(project, "S7-1200 station_1");
            var plc = Software<PlcSoftware>(station.DeviceItems).Single(software => software.Name == "PLC_1");
            var block = FindBlock(plc.BlockGroup);
            Console.WriteLine("DB_WTS_DN25_AutoTest " + (block == null ? "ABSENT" : block.GetType().Name + " number=" + block.Number));
            if (archive) {
                var instance = block as InstanceDB;
                if (instance == null || instance.Number != 56 || instance.InstanceOfName != "FB_WTS_DN25_AutoTest") throw new InvalidOperationException("DB56 instance mismatch");
                hmi.Connections.Single(link => link.Partner == plc.Name && link.Station == station.Name && link.CommunicationDriver == "SIMATIC S7 1200/1500");
                var folder = Directory.CreateDirectory(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "WaterTestSystem", "DN25-" + Guid.NewGuid().ToString("N")));
                Console.WriteLine("OUTPUT " + folder.FullName);
                var targetDirectory = new DirectoryInfo(Path.GetFullPath(folder.FullName) + Path.DirectorySeparatorChar);
                project.Archive(targetDirectory, "DN25.zap20", ProjectArchivationMode.Compressed);
                Console.WriteLine("ARCHIVED " + folder.GetFiles("*.zap20").Single().FullName);
            }
        }
    }

    static Device DeviceByName(Project project, string name)
    {
        var device = project.Devices.Find(name) ?? project.UngroupedDevicesGroup.Devices.Find(name);
        if (device != null) return device;
        Visit(project.DeviceGroups, "", group => group.Name, group => group.Groups, (group, prefix) => {
            if (device == null) device = group.Devices.Find(name);
        });
        if (device == null) throw new InvalidOperationException("Missing device: " + name);
        return device;
    }

    static IEnumerable<T> Software<T>(IEnumerable<DeviceItem> items) where T : class
    {
        foreach (var item in items) {
            var container = item.GetService<SoftwareContainer>();
            if (container != null && container.Software is T) yield return (T)(object)container.Software;
            foreach (var child in Software<T>(item.DeviceItems)) yield return child;
        }
    }

    static void Visit<T>(IEnumerable<T> groups, string parent, Func<T,string> name, Func<T,IEnumerable<T>> children, Action<T,string> action)
    {
        foreach (var group in groups) {
            var prefix = parent + name(group) + "/";
            action(group, prefix);
            Visit(children(group), prefix, name, children, action);
        }
    }

    static PlcBlock FindBlock(PlcBlockGroup group)
    {
        return group.Blocks.Find("DB_WTS_DN25_AutoTest") ?? group.Groups.Select(child => FindBlock(child)).FirstOrDefault(block => block != null);
    }
}