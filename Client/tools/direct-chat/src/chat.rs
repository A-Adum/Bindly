//! The one change Bindly makes to TAGame.upk: three commands at the end of
//! MatchStatsExporter_TA.ProcessSocketCommand that send a chat message the way the
//! game's own chat box does. Script building follows Hebnix's chat_test.rs and
//! workshop_host.rs (Apache-2.0), reduced to player chat.
use crate::script_patch::{Script, replace_script};
use crate::upk_package::UpkPackage;

pub const FUNCTION: &str = "MatchStatsExporter_TA.ProcessSocketCommand";
pub const MARKER: &str = "{\"Command\":\"BindlySay";
/// return nothing; end of script
const END: &[u8] = &[0x04, 0x0b, 0x4c];
const CHANNELS: [(&str, &str); 3] = [
    ("All", "SendGlobalChatMessage"),
    ("Team", "SendTeamChatMessage"),
    ("Party", "SendPartyChatMessage"),
];

type Result<T, E = String> = std::result::Result<T, E>;

struct Builder<'a>(&'a UpkPackage);

fn raw(bytes: &[u8]) -> Script {
    Script::from_parts(bytes.to_vec(), 0)
}

fn native(opcode: u8, args: &[Script]) -> Script {
    let mut s = raw(&[opcode]);
    for arg in args {
        s.append(arg);
    }
    s.raw(&[0x16]);
    s
}

fn string(text: &str) -> Script {
    let mut s = raw(&[0x1f]);
    s.raw(text.as_bytes()).raw(&[0]);
    s
}

fn word(value: usize) -> Result<[u8; 2]> {
    Ok(u16::try_from(value).map_err(|_| "The chat command is past the script limit")?.to_le_bytes())
}

impl Builder<'_> {
    fn object(&self, path: &str) -> Result<i32> {
        self.0.find_object(path).ok_or_else(|| {
            format!("{path} is missing. Rocket League changed; this patch needs an update.")
        })
    }
    fn field(&self, op: u8, path: &str) -> Result<Script> {
        let mut s = raw(&[op]);
        s.object(self.object(path)?);
        Ok(s)
    }
    fn call(&self, path: &str, args: &[Script]) -> Result<Script> {
        let mut s = self.field(0x1c, path)?;
        for arg in args {
            s.append(arg);
        }
        s.raw(&[0x16]);
        Ok(s)
    }
    /// `target.body`, with the property the body returns.
    fn context(&self, target: Script, body: Script, property: Option<&str>) -> Result<Script> {
        let mut s = raw(&[0x19, 0]);
        s.append(&target).raw(&word(body.mem_size())?);
        s.object(property.map(|p| self.object(p)).transpose()?.unwrap_or(0));
        s.raw(&[0]).append(&body);
        Ok(s)
    }
    /// `target.function(args)` for a function with a return value.
    fn method(&self, target: Script, function: &str, args: &[Script]) -> Result<Script> {
        self.context(target, self.call(function, args)?, Some(&format!("{function}.ReturnValue")))
    }
    fn command_json(&self) -> Result<Script> {
        self.field(0x46, &format!("{FUNCTION}.CommandJson"))
    }
    /// `class'JsonObject'.static.DecodeJson(CommandJson).GetObject("Data").GetStringValue("Text")`
    fn text(&self) -> Result<Script> {
        let decode = self.call("Engine.JsonObject.DecodeJson", &[self.command_json()?])?;
        let mut json = raw(&[0x5e, 0x12, 0, 0x20]);
        json.object(self.object("Engine.JsonObject")?)
            .raw(&word(decode.mem_size())?)
            .object(self.object("Engine.JsonObject.DecodeJson.ReturnValue")?)
            .raw(&[0])
            .append(&decode);
        let data = self.method(json, "Engine.JsonObject.GetObject", &[string("Data")])?;
        self.method(data, "Engine.JsonObject.GetStringValue", &[string("Text")])
    }
    /// `GFxData_Chat_TA(GetShell(PrimaryPC.GetLocalPlayer()).DataStore.GetObject(class'GFxData_Chat_TA'))`
    fn chat_box(&self) -> Result<Script> {
        let player = self.method(
            self.field(0x01, "MatchStatsExporter_TA.PrimaryPC")?,
            "PlayerControllerBase_TA.GetLocalPlayer",
            &[],
        )?;
        let store = self.context(
            self.call("GFxShell_TA.GetShell", &[player])?,
            self.field(0x01, "ProjectX.GFxShell_X.DataStore")?,
            Some("ProjectX.GFxShell_X.DataStore"),
        )?;
        let class = self.field(0x20, "GFxData_Chat_TA")?;
        let object = self.method(store, "ProjectX.GFxDataStore_X.GetObject", &[class, raw(&[0x48])])?;
        let mut cast = self.field(0x2e, "GFxData_Chat_TA")?;
        cast.append(&object);
        Ok(cast)
    }
    /// `if (Left(CommandJson, len) == prefix) { chat.Send..(Text, false); return; }`
    /// `base` is where the block starts in memory; jump targets count from the function's start.
    fn block(&self, base: usize, prefix: &str, function: &str) -> Result<Script> {
        let length = u8::try_from(prefix.len()).map_err(|_| "The command name is too long")?;
        let left = native(0x80, &[self.command_json()?, raw(&[0x24, length])]);
        let condition = native(0xbf, &[left, string(prefix)]);
        let send = self.call(&format!("GFxData_Chat_TA.{function}"), &[self.text()?, raw(&[0x28])])?;
        let mut body = self.context(self.chat_box()?, send, None)?;
        body.raw(&[0x04, 0x0b]);
        let mut s = raw(&[0x07]);
        s.raw(&word(base + 3 + condition.mem_size() + body.mem_size())?)
            .append(&condition)
            .append(&body);
        Ok(s)
    }
}

/// The function's export index and its script.
pub fn script(upk: &UpkPackage) -> Result<(usize, Script)> {
    let index = upk
        .find_object(FUNCTION)
        .filter(|i| *i > 0)
        .ok_or_else(|| format!("{FUNCTION} was not found"))? as usize
        - 1;
    let e = &upk.exports[index];
    let bytes = upk
        .image
        .get(e.serial_offset..e.serial_offset + e.serial_size)
        .ok_or("The command function is outside the package")?;
    Ok((index, Script::of_function(bytes)?))
}

pub fn contains(script: &Script, text: &str) -> bool {
    script.bytes().windows(text.len()).any(|w| w == text.as_bytes())
}

/// Adds the commands `<command>All`, `<command>Team` and `<command>Party`.
pub fn add(upk: &mut UpkPackage, command: &str) -> Result<usize> {
    let (index, mut code) = script(upk)?;
    if contains(&code, MARKER) {
        return Err("Direct chat is already in this TAGame.upk.".into());
    }
    if !code.bytes().ends_with(END) {
        return Err(format!("{FUNCTION} changed layout. This patch needs an update."));
    }
    let base = code.mem_size() - END.len();
    let mut blocks = Script::new();
    for (channel, function) in CHANNELS {
        let prefix = format!("{{\"Command\":\"{command}{channel}\",\"Data\":");
        let block = Builder(upk).block(base + blocks.mem_size(), &prefix, function)?;
        blocks.append(&block);
    }
    code.insert_before_tail(END.len(), &blocks);
    replace_script(upk, FUNCTION, &code)?;
    Ok(index)
}
