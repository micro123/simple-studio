const $ = (id) => document.getElementById(id);
const paths = {
  rail: "M3 4h18v16H3zM9 4v16",
  close: "M5 5l14 14M19 5 5 19",
  project: "M3 6h7l2 3h9v11H3zM3 9h9",
  file: "M4 3h16v18H4zM4 8h16M10 8v13",
  chat: "M3 4h18v13H9l-5 4v-4H3z",
  edit: "M5 15 16 4l4 4L9 19l-5 1zM14 6l4 4",
  delete: "M4 6h16M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7m4-7v7",
  refresh: "M20 10a8 8 0 1 0-2 8M20 4v6h-6",
  plus: "M12 4v16M4 12h16",
  context: "M8 4H4v4m0 8v4h4m8 0h4v-4m0-8V4h-4M8 8h8v8H8z",
  send: "M12 20V4m-7 7 7-7 7 7",
  stop: "M6 6h12v12H6z",
  arrow: "M5 17 17 5M6 5h11v11",
  copy: "M8 8h12v13H8zM4 16V4h12",
  assistant: "M20 7l-8-5-9 6 17 9-8 5-8-5M7 11l-4 3 9 7m5-8 4-3-9-7",
  log: "M4 4h16v16H4zM8 8h8M8 12h8M8 16h5",
};
function icon(name) {
  const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("aria-hidden", "true");
  const path = document.createElementNS(svg.namespaceURI, "path");
  for (const [k, v] of Object.entries({
    d: paths[name],
    fill: name === "stop" ? "currentColor" : "none",
    stroke: "currentColor",
    "stroke-width": "1.8",
    "stroke-linecap": "round",
    "stroke-linejoin": "round",
  }))
    path.setAttribute(k, v);
  svg.append(path);
  return svg;
}
function node(tag, text, cls) {
  const e = document.createElement(tag);
  if (text) e.textContent = text;
  if (cls) e.className = cls;
  return e;
}
function button(label, key, click, cls) {
  const el = node("button", "", cls);
  el.append(icon(key), node("span", label));
  el.title = label;
  el.onclick = click;
  return el;
}
for (const e of document.querySelectorAll("[data-i]")) e.prepend(icon(e.dataset.i));
let key = location.hash.slice(1) || sessionStorage.getItem("agent");
sessionStorage.setItem("agent", key);
history.replaceState(null, "", "/");
let state,
  sending = false;
let logsVisible = false;
const drafts = new Map(),
  attachments = new Map();
const small = matchMedia("(max-width:780px)");
function collapse(value) {
  document.body.classList.toggle("collapsed", value);
}
collapse(small.matches);
small.onchange = () => collapse(small.matches);
$("toggle").onclick = () => collapse(!document.body.classList.contains("collapsed"));
$("hideRail").onclick = () => collapse(true);
document.addEventListener("keydown", (e) => {
  if (e.key === "Escape" && small.matches) collapse(true);
});
function error(text) {
  $("notice").className = "error";
  $("notice").textContent = text === "Failed to fetch" ? "未连接到本地 Agent，请从 Studio 重新打开。" : text;
}
async function request(op, params = {}) {
  const response = await fetch("/api", {
    method: "POST",
    headers: { "X-Studio": key, "Content-Type": "application/json" },
    body: JSON.stringify({ op, ...params }),
  });
  if (response.status === 403) throw Error("会话入口已失效，请从 Studio 重新打开");
  const data = await response.json();
  if (!response.ok) throw Error(data.error);
  return data;
}
async function act(op, params = {}) {
  try {
    const data = await request(op, params);
    if (!state || data.version > state.version) render(data);
  } catch (e) {
    error(e.message);
  }
}
async function poll() {
  await act("poll", { version: state?.version });
  setTimeout(poll, state && Object.keys(state.jobs).length ? 300 : 1100);
}
function setLogView(visible) {
  logsVisible = visible;
  $("feed").hidden = visible;
  $("bottom").hidden = visible;
  $("logView").hidden = !visible;
  $("logs").title = visible ? "返回对话" : "查看 Agent 与 MCP 日志";
  if (visible) loadLogs();
  else if (state) render(state);
}
async function loadLogs() {
  try {
    const data = await request("logs");
    const list = $("logList");
    list.replaceChildren();
    const names = {
      agent_started: "Agent 启动",
      request_started: "请求开始",
      responses_started: "Responses 开始",
      responses_round: "Responses 轮次",
      mcp_call: "MCP 工具调用",
      responses_completed: "Responses 完成",
      request_completed: "请求完成",
      request_failed: "请求失败",
      request_stopped: "请求停止",
      responses_limit: "达到工具轮次上限",
      responses_failed: "Responses 失败",
      studio_snapshot: "Studio 工作台快照",
    };
    for (const item of data.logs) {
      const row = node("div", "", "logEntry");
      const timeText = new Date(Number(item.time) / 1e6).toLocaleString();
      const detail = Object.entries(item)
        .filter(([key]) => key !== "time" && key !== "event")
        .map(([key, value]) => `${key}=${typeof value === "string" ? value : JSON.stringify(value)}`)
        .join("  ");
      row.append(
        node("time", timeText),
        node("span", names[item.event] || item.event, "event"),
        node("span", detail, "detail"),
      );
      list.append(row);
    }
    if (!data.logs.length) list.append(node("p", "暂无 Agent 或 MCP 日志。"));
  } catch (e) {
    error(e.message);
  }
}
function switchScope(scope) {
  if (small.matches) collapse(true);
  act("scope", { scope });
}
function select(chat) {
  if (small.matches) collapse(true);
  act("resume", { chat });
}
function setDraft(text, remember = true) {
  if (remember) drafts.set(state.active, text);
  $("question").value = text;
  adjust();
}
function adjust() {
  const box = $("question");
  box.style.height = "auto";
  box.style.height = box.scrollHeight + "px";
  $("send").disabled =
    sending ||
    !state.configured ||
    (!state.jobs[state.active] &&
      (!box.value.trim() || (!!state.scope && !state.pages.includes(state.scope))));
}
function render(data) {
  const previous = state;
  const changed = data.active !== previous?.active || data.opened !== previous?.opened;
  const done = data.finished[data.active] > (previous?.version || 0);
  if (previous)
    for (const [id, v] of Object.entries(data.finished)) {
      if (v > previous.version) {
        drafts.delete(Number(id));
        attachments.delete(Number(id));
      }
    }
  state = data;
  if (logsVisible) return;
  document.documentElement.classList.toggle("dark", data.dark);
  document.title = data.project + " · Studio 助手";
  $("model").textContent = data.model;
  $("provider").textContent = data.provider;
  const { active, scope, control, turns, jobs } = data;
  const busy = !!jobs[active];
  const name = scope || "整个项目";
  const chat = data.chats.find((c) => c.id === active);
  const title = chat.title || "新会话";
  $("path").replaceChildren(data.project + " / ", node("b", name), " / " + title);
  $("path").title = $("path").textContent;
  $("project").classList.toggle("on", !scope);
  const files = [...new Set([...data.pages, ...data.chats.map((c) => c.scope).filter(Boolean)])];
  $("pages").replaceChildren(
    ...files.map((p) => button(p, "file", () => switchScope(p), "item" + (p === scope ? " on" : ""))),
  );
  $("chats").replaceChildren(
    ...data.chats
      .filter((c) => c.scope === scope)
      .map((c) =>
        button(
          c.title || "新会话",
          "chat",
          () => select(c.id),
          "item" + (c.id === active ? " on" : "") + (jobs[c.id] ? " busy" : ""),
        ),
      ),
  );
  $("delete").disabled = busy;
  const target = control || name;
  $("preview").replaceChildren(icon("context"), node("span", target));
  $("preview").title = "查看上下文 · " + target;
  if (changed || done) $("inspect").checked = false;
  if (changed || done) $("diagnose").checked = false;
  $("reportAccess").hidden = !!scope;
  $("diagnose").disabled = busy;
  $("inspect").disabled = busy;
  $("access").textContent = scope ? "查询本页（含未保存）" : "查询项目（含未保存）";
  $("attach").hidden = !scope;
  $("choose").hidden = !!scope;
  $("include").checked = !!attachments.get(active)?.length;
  $("choose").replaceChildren(
    icon("plus"),
    attachments.get(active)?.length ? "已选 " + attachments.get(active).length + " 个页面" : "附带页面",
  );
  $("welcome").textContent = scope ? "了解 " + target : "了解 " + data.project;
  $("hint").textContent = scope
    ? "这段对话关联 " + scope + "，勾选查询可读取工作台选区与未保存内容。"
    : "从工程配置和 GUI 页面清单出发，选择相关页面可以一起分析源码。";
  const prompts = control
    ? ["这个控件怎么用？请给出示例。", "如何绑定它的属性和事件？"]
    : scope
      ? ["解释这个页面的布局和控件层次", "如何在 Studio 中预览和调试这个页面？"]
      : ["介绍工程结构和主要页面", "如何配置构建、打包与回归测试？"];
  $("suggestions").replaceChildren(
    ...prompts.map((p) =>
      button(p, "arrow", () => {
        setDraft(p);
        $("question").focus();
      }),
    ),
  );
  $("empty").hidden = turns.length > 0 || busy;
  const list = $("messages");
  list.replaceChildren();
  function question(label, text) {
    const e = node("div", "", "question");
    e.append(node("small", label), text);
    list.append(e);
  }
  for (const turn of turns) {
    question(turn.label, turn.question);
    const source = node("div", "", "source");
    source.append(
      icon("assistant"),
      "Studio 助手",
      node(
        "small",
        turn.tools
          .map(
            (t) =>
              ({
                workbench_snapshot: "工作台快照",
                studio_diagnose: "项目诊断",
                project_query: "源码查询",
                studio_control: "选区控件",
                studio_help: "工作台指南",
                gui_list_controls: "SDK 目录",
                gui_describe_control: "成员说明",
                docs_search: "资料检索",
                docs_read: "资料正文",
              })[t] || t,
          )
          .join(" · "),
      ),
    );
    const answer = node("article");
    // Only the agent's HTML-disabled Markdown renderer produces this field.
    answer.innerHTML = turn.html;
    for (const pre of answer.querySelectorAll("pre")) {
      const code = pre.querySelector("code");
      const shell = node("div", "", "code");
      const bar = node("div", code.className.replace("language-", "") || "代码");
      const copy = button("复制", "copy", async () => {
        try {
          await navigator.clipboard.writeText(code.textContent);
        } catch {
          error("无法访问剪贴板，请选中代码后复制");
          return;
        }
        copy.lastChild.textContent = "已复制";
        setTimeout(() => (copy.lastChild.textContent = "复制"), 1500);
      });
      bar.append(copy);
      pre.replaceWith(shell);
      shell.append(bar, pre);
    }
    list.append(source, answer);
  }
  if (busy) question(target, jobs[active]);
  $("notice").className = data.error ? "error" : "";
  $("notice").textContent =
    data.error ||
    (busy ? "正在等待回答…" : scope && !data.pages.includes(scope) ? "文件已移除，历史仍可查看" : "");
  const input = $("question");
  input.disabled = busy;
  $("include").disabled = busy;
  $("choose").disabled = busy;
  $("send").replaceChildren(icon(busy ? "stop" : "send"));
  $("send").title = busy ? "停止" : "发送 (Enter)";
  $("send").setAttribute("aria-label", busy ? "停止" : "发送");
  if (changed || done || (!busy && previous?.jobs[active])) {
    const prefill =
      data.opened !== previous?.opened
        ? data.prompt || (control ? control + " 怎么用？请给一个简短示例。" : "")
        : "";
    setDraft(jobs[active] || drafts.get(active) || prefill, false);
    if (!small.matches && !busy && !$("modal").open) input.focus();
  }
  adjust();
  if (changed || busy || done) {
    const feed = $("feed");
    feed.scrollTop = feed.scrollHeight;
    if (done)
      list.querySelector("article:last-child")?.previousElementSibling?.scrollIntoView({ block: "nearest" });
  }
}
$("question").oninput = (e) => {
  drafts.set(state.active, e.target.value);
  adjust();
};
$("question").onkeydown = (e) => {
  if (e.key === "Enter" && !e.shiftKey && !e.isComposing) {
    e.preventDefault();
    $("send").click();
  }
};
$("send").onclick = async () => {
  const chat = state.active;
  sending = true;
  $("send").disabled = true;
  await (state.jobs[chat]
    ? act("stop", { chat })
    : act("send", {
        chat,
        inspect: $("inspect").checked,
        diagnose: $("diagnose").checked,
        question: $("question").value,
        files: attachments.get(chat) || [],
      }));
  sending = false;
  adjust();
};
$("include").onchange = (e) => attachments.set(state.active, e.target.checked ? [state.scope] : []);
$("project").onclick = () => switchScope("");
$("new").onclick = () => {
  if (small.matches) collapse(true);
  act("new", { scope: state.scope });
};
$("refresh").onclick = () => act("refresh");
$("logs").onclick = () => setLogView(!logsVisible);
$("logRefresh").onclick = loadLogs;
function modal(title, contents, label, submit) {
  const dialog = $("modal");
  $("caption").textContent = title;
  $("ok").textContent = label;
  $("ok").className = label === "删除" ? "error" : "";
  $("content").replaceChildren(...contents);
  dialog.returnValue = "";
  dialog.querySelector("form").onsubmit = (e) => {
    if (e.submitter?.value === "ok") submit();
  };
  dialog.showModal();
}
$("choose").onclick = () => {
  const chat = state.active;
  const labels = state.pages.map((p) => {
    const label = node("label");
    const input = node("input");
    input.type = "checkbox";
    input.checked = attachments.get(chat)?.includes(p);
    input.value = p;
    label.append(input, p);
    return label;
  });
  modal("仅在本轮附带已保存的 GUI 源码", labels.length ? labels : ["项目中没有 GUI 文件"], "确定", () => {
    attachments.set(
      chat,
      labels
        .map((e) => e.firstChild)
        .filter((e) => e.checked)
        .map((e) => e.value),
    );
    render(state);
  });
};
$("rename").onclick = () => {
  const chat = state.active;
  const input = node("input");
  input.type = "text";
  input.maxLength = 64;
  input.value = state.chats.find((c) => c.id === chat).title;
  input.placeholder = "会话名称";
  input.onkeydown = (e) => {
    if (e.key === "Enter") {
      e.preventDefault();
      $("ok").click();
    }
  };
  modal("重命名会话", [input], "保存", () => act("rename", { chat, title: input.value }));
  input.focus();
  input.select();
};
$("delete").onclick = () => {
  const chat = state.active;
  modal("删除会话", ["这会删除本机会话中的所有问答，无法撤销。关联的工程文件会保留。"], "删除", () => {
    drafts.delete(chat);
    attachments.delete(chat);
    act("delete", { chat });
  });
};
$("preview").onclick = async () => {
  try {
    const chat = state.active;
    const files = attachments.get(chat) || [];
    const summary = await request("preview", { chat });
    modal(
      "本轮发送范围",
      [
        node("p", "将发送问题、最近四轮问答和以下结构摘要。可调用只读工具查询控件目录和工作台用法。"),
        node(
          "p",
          $("inspect").checked
            ? state.scope
              ? "本轮工具可读取当前页源码、工作台选区及未保存修改。"
              : "本轮工具可读取项目的 GUI、脚本、C++ 源码、清单、工作台选区及未保存修改。"
            : "本轮未开放源码查询。",
        ),
        ...($("diagnose").checked
          ? [
              node(
                "p",
                "本轮可发送项目的运行控件、日志、异常、调试栈与变量、构建和发布状态。发送前请确认不含敏感数据。",
              ),
            ]
          : []),
        node("pre", JSON.stringify(summary, null, 2)),
        node("p", files.length ? "额外发送完整源码：" + files.join("、") : "未附带源码。"),
      ],
      "知道了",
      () => {},
    );
  } catch (e) {
    error(e.message);
  }
};
async function start() {
  const id = crypto.randomUUID().slice(0, 8);
  document.title = "Studio 助手 · " + id;
  try {
    await request("window", { id });
  } catch (e) {
    error(e.message);
  }
  poll();
}
start();
