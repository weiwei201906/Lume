import { defineConfig } from 'vitepress'
import { withMermaid } from 'vitepress-plugin-mermaid'

const repo = 'https://github.com/weiwei201906/Lume'

export default withMermaid(
  defineConfig({
    base: '/Lume/',
    title: 'Lume',
    description: 'A modular C++23 UI framework with keyed reconciliation, logical-DIP DPI, and a frame-paced engine.',
    cleanUrls: true,
    lastUpdated: true,
    ignoreDeadLinks: true,
    mermaid: {
      theme: 'neutral'
    },
    head: [['meta', { name: 'theme-color', content: '#2563eb' }]],
    themeConfig: {
      socialLinks: [{ icon: 'github', link: repo }],
      search: {
        provider: 'local'
      },
      editLink: {
        pattern: `${repo}/edit/main/docs/:path`,
        text: 'Edit this page on GitHub'
      },
      docFooter: {
        prev: 'Previous',
        next: 'Next'
      },
      outline: {
        level: [2, 3],
        label: 'On this page'
      },
      footer: {
        message: 'Released under the GPL-3.0-or-later license.',
        copyright: 'Copyright 2026 Wen Jianwei'
      },
      locales: {
        root: {
          label: 'English',
          lang: 'en-US',
          link: '/',
          themeConfig: {
            nav: [
              { text: 'Guide', link: '/', activeMatch: '^/(architecture|widgets|coroutines)?$' },
              { text: 'Packaging', link: '/packaging', activeMatch: '^/(packaging|backends)' },
              { text: 'Releases', link: `${repo}/releases` },
              { text: 'Contributing', link: '/contributing' }
            ],
            sidebar: [
              {
                text: 'Guide',
                items: [
                  { text: 'Overview', link: '/' },
                  { text: 'Architecture', link: '/architecture' },
                  { text: 'Widgets and input', link: '/widgets' },
                  { text: 'Coroutines', link: '/coroutines' }
                ]
              },
              {
                text: 'Packaging',
                items: [
                  { text: 'Packaging and CD', link: '/packaging' },
                  { text: 'Graphics backends', link: '/backends' }
                ]
              },
              {
                text: 'Project',
                items: [
                  { text: 'Contributing', link: '/contributing' },
                  { text: 'Documentation style', link: '/style' },
                  { text: 'v0.2.1 release notes', link: '/release-notes/v0.2.1' }
                ]
              }
            ],
            returnToTopLabel: 'Back to top',
            sidebarMenuLabel: 'Menu',
            darkModeSwitchLabel: 'Appearance',
            lightModeSwitchTitle: 'Switch to light mode',
            darkModeSwitchTitle: 'Switch to dark mode'
          }
        },
        zh: {
          label: '简体中文',
          lang: 'zh-CN',
          link: '/zh/',
          themeConfig: {
            nav: [
              { text: '指南', link: '/zh/', activeMatch: '^/zh/(architecture|widgets|coroutines)?$' },
              { text: '打包', link: '/zh/packaging', activeMatch: '^/zh/(packaging|backends)' },
              { text: '发布', link: `${repo}/releases` },
              { text: '参与贡献', link: '/zh/contributing' }
            ],
            sidebar: [
              {
                text: '指南',
                items: [
                  { text: '概览', link: '/zh/' },
                  { text: '架构', link: '/zh/architecture' },
                  { text: '组件与输入', link: '/zh/widgets' },
                  { text: '协程', link: '/zh/coroutines' }
                ]
              },
              {
                text: '打包',
                items: [
                  { text: '打包与 CD', link: '/zh/packaging' },
                  { text: '图形后端', link: '/zh/backends' }
                ]
              },
              {
                text: '项目',
                items: [
                  { text: '参与贡献', link: '/zh/contributing' },
                  { text: '文档规范', link: '/zh/style' },
                  { text: 'v0.2.1 发布说明', link: '/zh/release-notes/v0.2.1' }
                ]
              }
            ],
            outline: {
              level: [2, 3],
              label: '本页目录'
            },
            docFooter: {
              prev: '上一篇',
              next: '下一篇'
            },
            editLink: {
              pattern: `${repo}/edit/main/docs/:path`,
              text: '在 GitHub 编辑本页'
            },
            returnToTopLabel: '回到顶部',
            sidebarMenuLabel: '菜单',
            darkModeSwitchLabel: '外观',
            lightModeSwitchTitle: '切换到浅色模式',
            darkModeSwitchTitle: '切换到深色模式'
          }
        }
      }
    }
  })
)
