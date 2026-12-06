import { B as BasePage } from './base-page-bd62aef9.js';
import { n as normalizeBrowserLaunchMode } from './display-resolver-b7d76f5e.js';

const DEFAULT_BROWSER_URL = 'https://chat.deepseek.com/';

const ALLOWED_SCHEMES = ['http', 'https', 'about', 'file'];

// 自动进入浏览器的冷却时间(ms):WPE崩溃被踢回启动页后,10秒内不再自动重进,
// 避免「崩溃→自动重进→再崩溃」的无限循环。模块级变量在页面重建时仍保留。
let _lastAutoLaunchTime = 0;
const AUTO_LAUNCH_COOLDOWN_MS = 10000;

const BROWSER_APP_ID = '8002482420830506';
const DESKTOP_APP_ID = '8080222437664451';

/**
 * 关闭 falcon 内置的左滑返回手势,避免把 frame 页 pop 回纯黑的 index 启动页。
 * 接口来自 libfalcon.so 的 JSAms($am),按窗口生效。
 */
function disableLeftSwipeBack(tag) {
  try {
    if (typeof $am !== 'undefined' && $am && typeof $am.disableLeftSwipeBackForJs === 'function') {
      $am.disableLeftSwipeBackForJs();
      console.warn(`left swipe back disabled by $am (${tag})`);
      return true
    }
  } catch (err) {
    console.warn(`disable left swipe back ($am) failed ${err}`);
  }
  try {
    if (typeof $falcon !== 'undefined' && $falcon && typeof $falcon.disableLeftSwipeBack === 'function') {
      $falcon.disableLeftSwipeBack();
      console.warn(`left swipe back disabled by $falcon (${tag})`);
      return true
    }
  } catch (err) {
    console.warn(`disable left swipe back ($falcon) failed ${err}`);
  }
  return false
}

function switchToDesktopApp(reason) {
  try {
    if (typeof $falcon !== 'undefined' && $falcon && typeof $falcon.navToApp === 'function') {
      $falcon.navToApp(DESKTOP_APP_ID);
      console.warn(`exit browser app: navToApp(desktop) sent (${reason})`);
      return true
    }
  } catch (err) {
    console.warn(`exit browser app: navToApp failed ${err}`);
  }
  return false
}

/**
 * 直接关闭浏览器 miniapp 回到桌面,而不是停留在纯黑的 index 启动页。
 */
function exitBrowserApp(reason) {
  console.warn(`exit browser app: ${reason}`);
  let closeRequested = false;
  try {
    if (typeof $am !== 'undefined' && $am && typeof $am.closeApp === 'function') {
      $am.closeApp(BROWSER_APP_ID);
      closeRequested = true;
    }
  } catch (err) {
    console.warn(`exit browser app: $am.closeApp failed ${err}`);
  }
  if (!closeRequested) {
    try {
      if (typeof $falcon !== 'undefined' && $falcon && typeof $falcon.closeApp === 'function') {
        $falcon.closeApp(BROWSER_APP_ID);
        closeRequested = true;
      }
    } catch (err) {
      console.warn(`exit browser app: $falcon.closeApp failed ${err}`);
    }
  }
  if (!closeRequested) {
    switchToDesktopApp(reason);
    return
  }
  setTimeout(function () {
    let top = '';
    try {
      if (typeof $am !== 'undefined' && $am && typeof $am.getTopApp === 'function') {
        top = $am.getTopApp();
      }
    } catch (err) {
      console.warn(`exit browser app: getTopApp failed ${err}`);
    }
    console.warn(`exit browser app: top app after close = ${JSON.stringify(top)}`);
    if (!top || top === BROWSER_APP_ID || (top && top.appid === BROWSER_APP_ID)) {
      switchToDesktopApp(reason);
    }
  }, 600);
}

function normalizeLaunchUrl(url) {
  const value = `${url || ''}`.trim();
  if (!value) return DEFAULT_BROWSER_URL
  if (value === 'baidu') return DEFAULT_BROWSER_URL
  if (value === 'bing') return 'https://www.bing.com/'

  const schemeMatch = value.match(/^([a-z][a-z0-9+.-]*):/i);
  if (schemeMatch) {
    const scheme = schemeMatch[1].toLowerCase();
    return ALLOWED_SCHEMES.indexOf(scheme) >= 0 ? value : DEFAULT_BROWSER_URL
  }
  if (value.indexOf('://') >= 0) return DEFAULT_BROWSER_URL
  if (/\s/.test(value) || value.indexOf('.') < 0) {
    return `https://m.baidu.com/s?word=${encodeURIComponent(value)}`
  }
  // IP地址或localhost默认用HTTP(校园网登录页/路由器管理页通常是HTTP)
  if (/^(\d{1,3}\.){3}\d{1,3}$/.test(value) || /^localhost/i.test(value)) {
    return `http://${value}`
  }
  // 校园网/企业网登录页域名通常是HTTP,强制HTTPS会导致证书错误或连接失败
  if (/(^|\.)(login|auth|wlan|portal|captive|sso|cas|wifi|wireless|net|drcom|radius|safe|network)\./i.test(value)
      || (/\.(edu|gov|cn)(:|\/|$)/i.test(value) && /(login|auth|wlan|portal|sso|cas)/i.test(value))) {
    return `http://${value}`
  }
  return `https://${value}`
}

//

const DEFAULT_BROWSER_MODE = 'last';

var script = {
  name: 'index',
  data() {
    return {
      busy: false,
      statusText: 'Ready',
      messageText: '准备启动 Web 浏览器',
      detailText: '',
    }
  },
  mounted() {
    disableLeftSwipeBack('index mounted');
    this.applyPageOptions(this.pageOptions(), true);
    // 点图标即进入浏览器:不再需要「启动浏览器」按钮。
    this.scheduleAutoLaunch();
  },
  onShow() {
    disableLeftSwipeBack('index onShow');
    this.applyPageOptions(this.pageOptions(), true);
    this.scheduleAutoLaunch();
  },
  onNewOptions(options) {
    this.applyPageOptions(options || {}, true);
    this.scheduleAutoLaunch();
  },
  methods: {
    pageOptions() {
      return this.$page && this.$page.options ? this.$page.options : {}
    },
    applyPageOptions(options, resetTransient) {
      const pageOptions = options || {};
      const wasLaunching = this.busy || this.messageText === '正在进入浏览器';
      if (resetTransient || this.busy) {
        this.busy = false;
        this.statusText = 'Ready';
        this.messageText = '准备启动 Web 浏览器';
      }
      if (pageOptions.browserStatus) {
        this.detailText = `${pageOptions.browserStatus}`;
      } else if (resetTransient && wasLaunching) {
        this.detailText = '';
      }
    },
    readInitialUrl() {
      const page = this.$page || {};
      const app = typeof $falcon !== 'undefined' && $falcon.$app;
      const candidates = [
        page.loadOptions,
        page.newOptions,
        page.options,
        app && app.launchOptions,
      ];
      for (let i = 0; i < candidates.length; i += 1) {
        const options = candidates[i] || {};
        const raw = options.url || options.href || options.u;
        if (raw) {
          try {
            return normalizeLaunchUrl(decodeURIComponent(`${raw}`))
          } catch (err) {
            return normalizeLaunchUrl(raw)
          }
        }
      }
      return DEFAULT_BROWSER_URL
    },
    /**
     * 自动进入浏览器。
     *
     * 生命周期里 mounted / onShow / onNewOptions 都可能触发,必须去重,
     * 否则会连续 navTo 多次(frame 被反复创建,表现为闪屏)。
     * 从浏览器返回时(带 browserStatus)也不再自动进入,避免用户无法停留在本页。
     */
    scheduleAutoLaunch() {
      const self = this;
      if (self._autoLaunchTimer || self._autoLaunchDone) return
      var opts = self.pageOptions();
      if (self._forceLaunch) {
        opts = {};
        self._forceLaunch = false;
      }
      if (opts && opts.browserStatus) {
        // 从 frame 返回(旧逻辑会停在纯黑启动页):直接关闭浏览器 app 回桌面。
        console.warn(`index: returned from frame (${opts.browserStatus}), closing browser app`);
        exitBrowserApp(opts.browserStatus);
        // 兜底:如果退出后仍停留在本页,冷却结束后强制重新进入,避免黑屏。
        self._forceLaunch = true;
        if (!self._autoLaunchTimer) {
          self._autoLaunchTimer = setTimeout(function () {
            self._autoLaunchTimer = null;
            self.scheduleAutoLaunch();
          }, AUTO_LAUNCH_COOLDOWN_MS + 500);
        }
        return
      }
      // 冷却时间:刚崩溃被踢回后短时间内不再自动重进,打破无限循环。
      // 但必须安排一次延迟重试,否则用户会永久停在黑色启动页。
      const elapsed = Date.now() - _lastAutoLaunchTime;
      if (elapsed < AUTO_LAUNCH_COOLDOWN_MS) {
        const wait = AUTO_LAUNCH_COOLDOWN_MS - elapsed + 100;
        console.warn(`auto-launch suppressed; retry in ${wait}ms`);
        if (!self._autoLaunchTimer) {
          self._autoLaunchTimer = setTimeout(function () {
            self._autoLaunchTimer = null;
            self.scheduleAutoLaunch();
          }, wait);
        }
        return
      }
      // 等待页面挂载完成+选项解析,120ms确保WPE启动资源就绪,
      // 过短(30ms)会导致WPE启动时资源竞争崩溃→被踢回index→黑屏循环
      self._autoLaunchTimer = setTimeout(function () {
        self._autoLaunchTimer = null;
        if (self._autoLaunchDone) return
        self._autoLaunchDone = true;
        self.launchBrowser();
      }, 120);
    },
    launchBrowser() {
      if (this.busy) return
      this._autoLaunchDone = true;   // 标记已进入过,防止 onShow 再触发一次
      _lastAutoLaunchTime = Date.now();  // 记录进入时间,用于冷却去重
      this.busy = true;
      this.statusText = 'Starting';
      this.messageText = '正在进入浏览器';
      this.detailText = '';

      try {
        $falcon.navTo('frame', {
          url: this.readInitialUrl(),
          // 旋转模式不再在开屏页选择:统一用「沿用上次」,
          // 实际模式由浏览器内「设置 → 显示模式」决定并持久化到 display-mode 文件。
          browserMode: DEFAULT_BROWSER_MODE,
          returnPage: 'index',
        });
      } catch (err) {
        const message = err && err.message ? err.message : `${err}`;
        this.statusText = 'Error';
        this.messageText = '浏览器启动失败';
        this.detailText = message;
        console.warn(`launch browser nav failed ${message}`);
        this.busy = false;
      }
    },
  },
};

var style_0 = { "_": {
  "launcher-page": {
    "width": "100vw",
    "height": "100vh",
    "backgroundColor": "#0c1014",
    "color": "#f5f7fa",
    "alignItems": "center",
    "justifyContent": "center",
    "overflow": "hidden"
  },
  "launcher-shell": {
    "backgroundColor": "#0c1014",
    "color": "#f5f7fa",
    "width": "100vw",
    "height": "100vh"
  },
  "topbar": {
    "height": "38px",
    "paddingLeft": "12px",
    "paddingRight": "12px",
    "flexDirection": "row",
    "alignItems": "center",
    "justifyContent": "space-between",
    "backgroundColor": "#151b22"
  },
  "title": {
    "fontSize": "18px",
    "color": "#ffffff"
  },
  "status": {
    "fontSize": "14px",
    "color": "#8fd0ff"
  },
  "content": {
    "paddingLeft": "10px",
    "paddingRight": "10px",
    "paddingTop": "8px"
  },
  "message": {
    "fontSize": "18px",
    "color": "#ffffff"
  },
  "detail": {
    "marginTop": "8px",
    "fontSize": "15px",
    "color": "#ffb4a8"
  },
  "mode-block": {
    "marginTop": "8px"
  },
  "section-label": {
    "fontSize": "13px",
    "color": "#9fb1c0"
  },
  "mode-row": {
    "flexDirection": "row",
    "alignItems": "center",
    "marginTop": "5px"
  },
  "button-row": {
    "flexDirection": "row",
    "alignItems": "center"
  },
  "mode-option": {
    "marginRight": "6px",
    "width": "80px",
    "height": "40px",
    "lineHeight": "40px",
    "textAlign": "center",
    "borderRadius": "8px",
    "fontSize": "16px",
    "color": "#d9e6f2",
    "backgroundColor": "#26323d"
  },
  "mode-option-last": {
    "width": "110px"
  },
  "mode-option-active": {
    "color": "#081018",
    "backgroundColor": "#8fd0ff"
  },
  "primary-button": {
    "marginTop": "10px",
    "marginRight": "8px",
    "width": "220px",
    "height": "52px",
    "lineHeight": "52px",
    "textAlign": "center",
    "borderRadius": "10px",
    "fontSize": "20px",
    "color": "#081018",
    "backgroundColor": "#79d66b"
  }
} };

var render = function (){
var _vm=this;var _h=_vm.$createElement;var _c=_vm._self._c||_h;
  // 启动页不显示任何文字:点图标后直接黑屏跳转 frame,
  // 避免「正在进入浏览器」界面反复出现。
  return _c('div', {
    staticClass: ["launcher-page"],
    on: {
      "click": function($event) {
        return _vm.launchBrowser()
      }
    }
  })
};

var staticRenderFns=[];
render._withStripped = true;
  
const __file = 'src/pages/index/index.vue';
const _scopeId = 'data-v-1badc801';

const _exports = script;

_exports.render = render;
_exports.staticRenderFns = staticRenderFns;
_exports._compiled = true;
_exports._scopeId = _scopeId;
_exports.themes = {};
_exports.style = Object.assign({}, style_0['_']);
_exports.__file = __file;

var IndexComponent = _exports;

class PageIndex extends BasePage {
  onLoad(options) {
    super.onLoad(options);
    this.setRootComponent(IndexComponent);
  }
}

export { PageIndex as default };
