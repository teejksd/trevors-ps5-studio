using System;
using System.IO;
using System.Text;
using System.Reflection;
using System.Diagnostics;
using System.Net;
using System.Threading;
using System.Windows.Forms;
using System.Security.Cryptography;
using Microsoft.Win32;
using System.Runtime.InteropServices;
[assembly:AssemblyTitle("Trevor's PS5 Studio")]
[assembly:AssemblyVersion(Build.Version)]
[assembly:AssemblyFileVersion(Build.Version)]
static class Studio {
 const string Name="Trevor's PS5 Studio", Repo="https://github.com/teejksd/trevors-ps5-studio/releases/";
 const string Reg=@"Software\Microsoft\Windows\CurrentVersion\Uninstall\TrevorPS5Studio";
 static string root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"TrevorPS5Studio");
 static string folder {get{return Path.Combine(root,"v"+Build.Version);}}
 static string launcher {get{return Path.Combine(folder,"TrevorStudio.exe");}}
 static string player {get{return Path.Combine(folder,"Capture.exe");}}
 static string cache {get{return Path.Combine(root,"Pending");}}
 static string self=Assembly.GetExecutingAssembly().Location;
 static string Link(Environment.SpecialFolder kind){return Path.Combine(Environment.GetFolderPath(kind),Name+".lnk");}
 static void Shortcut(Environment.SpecialFolder kind){
  dynamic shell=Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
  dynamic link=shell.CreateShortcut(Link(kind));link.TargetPath=launcher;link.Arguments="/run";link.WorkingDirectory=folder;link.IconLocation=launcher+",0";link.Save();
 }
 static void Log(string msg){try{File.WriteAllText(Path.Combine(root,"update.log"),DateTime.UtcNow.ToString("u")+" "+msg);}catch{}}
 static void Deploy(){
  Directory.CreateDirectory(folder);
  if(!self.Equals(launcher,StringComparison.OrdinalIgnoreCase))File.Copy(self,launcher,true);
  using(Stream data=Assembly.GetExecutingAssembly().GetManifestResourceStream("Capture.exe"))
  using(var output=File.Create(player))data.CopyTo(output);
 }
 static void Install(){
  using(var old=Registry.CurrentUser.OpenSubKey(Reg)){
   if(old!=null && new Version((string)old.GetValue("DisplayVersion","0.0"))>new Version(Build.Version))throw new Exception("A newer version is installed.");
  }
  bool desktop=File.Exists(Link(Environment.SpecialFolder.DesktopDirectory))||!File.Exists(Link(Environment.SpecialFolder.Programs));
  Deploy();Shortcut(Environment.SpecialFolder.Programs);if(desktop)Shortcut(Environment.SpecialFolder.DesktopDirectory);
  using(var key=Registry.CurrentUser.CreateSubKey(Reg)){
   key.SetValue("DisplayName",Name);key.SetValue("DisplayVersion",Build.Version);
   key.SetValue("UninstallString","\""+launcher+"\" /remove");key.SetValue("DisplayIcon",launcher);
   key.SetValue("InstallLocation",folder);key.SetValue("Publisher","teejksd");
  }
  Log("Installed "+Build.Version);
 }
 static void Remove(){
  if(MessageBox.Show("Remove "+Name+"? Captures in Videos will be kept.",Name,MessageBoxButtons.YesNo)!=DialogResult.Yes)return;
  File.Delete(Link(Environment.SpecialFolder.Programs));File.Delete(Link(Environment.SpecialFolder.DesktopDirectory));
  Registry.CurrentUser.DeleteSubKeyTree(Reg,false);
  // The running launcher is locked until exit. Remove only known files.
  foreach(string d in Directory.GetDirectories(root,"v*")){
   Version v;if(!Version.TryParse(Path.GetFileName(d).Substring(1),out v))continue;
   File.Delete(Path.Combine(d,"Capture.exe"));
   string file=Path.Combine(d,"TrevorStudio.exe");
   if(!file.Equals(self,StringComparison.OrdinalIgnoreCase))File.Delete(file);
  }
  File.Delete(Path.Combine(cache,"Setup.exe"));File.Delete(Path.Combine(cache,"release.txt"));File.Delete(Path.Combine(root,"update.log"));
  string temp=Path.Combine(Path.GetTempPath(),"TrevorRemove-"+Guid.NewGuid()+".exe");
  File.Copy(self,temp);Process.Start(temp,"/cleanup "+Process.GetCurrentProcess().Id);
 }
 static byte[] Fetch(string url,int limit){
  var r=(HttpWebRequest)WebRequest.Create(url);r.Timeout=15000;r.ReadWriteTimeout=15000;r.UserAgent="TrevorStudio/"+Build.Version;
  using(var res=r.GetResponse())using(var s=res.GetResponseStream())using(var ms=new MemoryStream()){
   if(res.ResponseUri.Scheme!="https")throw new IOException("Expected HTTPS.");
   byte[] buf=new byte[65536];int n;
   while((n=s.Read(buf,0,buf.Length))>0){if(ms.Length+n>limit)throw new IOException("Update exceeds limit.");ms.Write(buf,0,n);}
   return ms.ToArray();
  }
 }
 static string Digest(byte[] data){using(var h=SHA256.Create())return Convert.ToBase64String(h.ComputeHash(data));}
 static Version Verify(string text,byte[] payload){
  string[] a=text.Trim().Split('|');if(a.Length!=3)throw new InvalidDataException();
  using(var rsa=new RSACryptoServiceProvider(new CspParameters(24))){
   rsa.PersistKeyInCsp=false;
   using(var sr=new StreamReader(Assembly.GetExecutingAssembly().GetManifestResourceStream("public.xml")))rsa.FromXmlString(sr.ReadToEnd());
   if(!rsa.VerifyData(Encoding.ASCII.GetBytes(a[0]+"|"+a[1]),"SHA256",Convert.FromBase64String(a[2])))throw new CryptographicException("Invalid release signature.");
  }
  if(payload!=null&&Digest(payload)!=a[1])throw new CryptographicException("Package mismatch.");
  var v=new Version(a[0]);if(v.ToString()!=a[0])throw new InvalidDataException();return v;
 }
 static string manifest {get{return Path.Combine(cache,"release.txt");}}
 static string package {get{return Path.Combine(cache,"Setup.exe");}}
 static bool Stage(string text,Func<Version,byte[]> download){
  Version next=Verify(text,null);if(next<=new Version(Build.Version)){Log("Current "+Build.Version);return false;}
  byte[] data=download(next);Verify(text,data);
  Directory.CreateDirectory(cache);File.WriteAllBytes(package,data);File.WriteAllText(manifest,text);Log("Ready "+next);return true;
 }
 static bool Ready(){
  if(!File.Exists(manifest)||!File.Exists(package))return false;
  try{return Verify(File.ReadAllText(manifest),File.ReadAllBytes(package))>new Version(Build.Version);}catch{return false;}
 }
 static void Run(){
  ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
  using(Process app=Process.Start(new ProcessStartInfo(player){WorkingDirectory=folder})){
   if(!Ready()){
    do{
     try{
      string text=Encoding.ASCII.GetString(Fetch(Repo+"latest/download/release.txt",4096));
      if(Stage(text,v=>Fetch(Repo+"download/v"+v+"/TrevorSetup.exe",128*1024*1024)))break;
     }catch(Exception e){Log("Update check failed. "+e.Message);}
    }while(!app.WaitForExit(14400000));
   }
   app.WaitForExit();
  }
  if(Ready())Process.Start(package,"/upgrade");
 }
 static void Test(string f,string m){
  root=Path.Combine(Path.GetTempPath(),"TrevorTest-"+Guid.NewGuid());Directory.CreateDirectory(root);
  try{
   Deploy();if(!File.Exists(player)||!File.Exists(launcher))throw new Exception("Deploy failed");
   string text=File.ReadAllText(m);byte[] bytes=File.ReadAllBytes(f);Verify(text,bytes);
   if(!Stage(text,v=>bytes)||!Ready())throw new Exception("New release not staged");
   bytes[100]^=1;File.WriteAllBytes(package,bytes);if(Ready())throw new Exception("Tampered file accepted");
   try{Verify("9.8.7|"+text.Split('|')[1]+"|"+text.Split('|')[2],null);throw new Exception("Forged version accepted");}catch(CryptographicException){}
  }finally{Directory.Delete(root,true);}
 }
 [STAThread]static int Main(string[] args){
  string op=args.Length>0?args[0]:"";
  try{
   if(op=="/test"){Test(args[1],args[2]);return 0;}
   if(op=="/cleanup"){
    try{Process.GetProcessById(int.Parse(args[1])).WaitForExit(15000);}catch{}
    File.Delete(launcher);try{Directory.Delete(folder);}catch{}return 0;
   }
   using(var gate=new Mutex(false,@"Local\TrevorPS5Studio-"+System.Security.Principal.WindowsIdentity.GetCurrent().User.Value)){
    try{if(!gate.WaitOne(op=="/upgrade"?30000:0)){if(op!="/upgrade")MessageBox.Show("Studio is already running. Close it before installing or removing it.",Name);return 1;}}catch(AbandonedMutexException){}
    try{
     if(op=="/run"){Run();return 0;}
     if(op=="/remove"){Remove();return 0;}
     if(op=="/upgrade"){Install();return 0;}
     if(MessageBox.Show("Install "+Name+" "+Build.Version+" for this Windows user?\n\nIncludes desktop and Start menu shortcuts. Verified updates download automatically from GitHub and install after you exit.\n\nSupports Elgato Game Capture Neo, HD60 X, HD60 S and HD60 S+ at 1080p.",Name,MessageBoxButtons.OKCancel,MessageBoxIcon.Information)!=DialogResult.OK)return 0;
     Install();
    }finally{gate.ReleaseMutex();}
   }
   Process.Start(launcher,"/run");return 0;
  }catch(Exception e){if(op=="/test")File.WriteAllText("test-error.txt",e.ToString());else if(op=="/upgrade")Log(e.Message);else MessageBox.Show(e.Message,Name);return 1;}
 }
}
