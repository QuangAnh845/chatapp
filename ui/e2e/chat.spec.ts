import { expect, test, type Page } from '@playwright/test'
import { mkdir } from 'node:fs/promises'

async function login(page: Page, username: string, password = 'Chatapp123!') {
  await page.goto('/')
  await page.getByLabel('Tên đăng nhập', { exact: true }).fill(username)
  await page.getByLabel('Mật khẩu', { exact: true }).fill(password)
  await page.getByRole('button', { name: 'Đăng nhập', exact: true }).click()
}

test('real login, live online/offline, session notes, search and logout', async ({ browser, page }) => {
  const errors: string[] = []
  page.on('pageerror', error => errors.push(error.message))
  await mkdir('artifacts', { recursive: true })
  await page.goto('/')
  await expect(page.getByRole('heading', { name: 'Chào bạn trở lại' })).toBeVisible()
  await page.screenshot({ path: 'artifacts/login.png', fullPage: true })
  await login(page, 'alice')
  await expect(page.getByRole('heading', { name: 'Ý tưởng hay, đừng để trôi.' })).toBeVisible()
  await expect(page.getByLabel('Nội dung ghi chú')).toBeEnabled()
  const context = await browser.newContext()
  const bob = await context.newPage()
  await login(bob, 'bob')
  const bobRow = page.getByRole('button', { name: 'Bob Đang online' })
  await expect(bobRow).toBeVisible()
  await page.getByLabel('Nội dung ghi chú').fill('Ý tưởng cho bài tập lớn: làm từng bước, kiểm tra thật kỹ. ✨')
  await page.getByRole('button', { name: 'Gửi ghi chú', exact: true }).click()
  await expect(page.getByLabel('Đã nhận lại ghi chú')).toHaveCount(1)
  await page.getByLabel('Nội dung ghi chú').fill('Hôm nay: hoàn thiện giao diện và thử đăng nhập bằng hai tài khoản. ✅')
  await page.getByLabel('Nội dung ghi chú').press('Enter')
  await expect(page.getByLabel('Đã nhận lại ghi chú')).toHaveCount(2)
  await page.screenshot({ path: 'artifacts/workspace.png', fullPage: true })
  await page.getByRole('button', { name: 'Tìm trong ghi chú', exact: true }).click()
  await page.getByLabel('Nội dung cần tìm').fill('Ý tưởng')
  await expect(page.locator('.message-bubble')).toHaveCount(1)
  await page.getByRole('button', { name: 'Đóng tìm kiếm ghi chú' }).click()
  await bobRow.click()
  await expect(page.getByLabel('Nội dung ghi chú')).toBeDisabled()
  await expect(page.getByText('Chưa hỗ trợ gửi tin cho người khác ở phiên bản này.')).toBeVisible()
  await bob.getByRole('button', { name: 'Đăng xuất', exact: true }).click()
  await expect(bob.getByRole('button', { name: 'Đăng nhập', exact: true })).toBeVisible()
  await expect(page.getByRole('button', { name: 'Bob Hiện không online' })).toBeVisible()
  await page.getByRole('button', { name: 'Ghi chú của tôi Bạn' }).click()
  await page.getByRole('button', { name: 'Đăng xuất', exact: true }).click()
  await expect(page.getByRole('button', { name: 'Đăng nhập', exact: true })).toBeVisible()
  expect(errors).toEqual([])
  await context.close()
})

test('wrong credentials and duplicate login show useful errors', async ({ browser, page }) => {
  await login(page, 'charlie', 'WrongPassword123!')
  await expect(page.getByRole('alert')).toContainText('Tên đăng nhập hoặc mật khẩu chưa đúng')
  await page.getByLabel('Mật khẩu', { exact: true }).fill('Chatapp123!')
  await page.getByRole('button', { name: 'Đăng nhập', exact: true }).click()
  await expect(page.getByRole('heading', { name: 'Ý tưởng hay, đừng để trôi.' })).toBeVisible()
  const context = await browser.newContext()
  const duplicate = await context.newPage()
  await login(duplicate, 'charlie')
  await expect(duplicate.getByRole('alert')).toContainText('Tài khoản đang đăng nhập ở một nơi khác')
  await page.getByRole('button', { name: 'Đăng xuất', exact: true }).click()
  await context.close()
})

test('mobile layout, note suggestions, emoji and keyboard send', async ({ page }) => {
  await page.setViewportSize({ width: 390, height: 844 })
  await login(page, 'david')
  await expect(page.getByRole('heading', { name: 'Tin nhắn.' })).toBeVisible()
  await page.getByRole('button', { name: 'Ghi chú của tôi Bạn' }).click()
  await expect(page.getByRole('heading', { name: 'Ý tưởng hay, đừng để trôi.' })).toBeVisible()
  await page.getByRole('button', { name: 'Việc cần làm', exact: true }).click()
  await page.getByRole('button', { name: 'Chọn biểu tượng cảm xúc', exact: true }).click()
  await page.getByRole('button', { name: 'Chèn ✅', exact: true }).click()
  await page.getByLabel('Nội dung ghi chú').press('Enter')
  await expect(page.getByLabel('Đã nhận lại ghi chú')).toHaveCount(1)
  expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true)
  await page.screenshot({ path: 'artifacts/mobile.png', fullPage: true })
  await page.getByRole('button', { name: 'Quay lại danh sách', exact: true }).click()
  await page.getByRole('button', { name: 'Nhóm chat', exact: true }).click()
  await expect(page.getByRole('heading', { name: 'Cùng nhau, sắp thôi.' })).toBeVisible()
})

test('lost connection returns to login and clears session notes', async ({ page }) => {
  await page.addInitScript(() => {
    const NativeWebSocket = window.WebSocket
    window.WebSocket = class extends NativeWebSocket {
      constructor(url: string | URL, protocols?: string | string[]) {
        super(url, protocols)
        ;(window as unknown as { testChatSocket: WebSocket }).testChatSocket = this
      }
    }
  })
  await login(page, 'eve')
  await page.getByLabel('Nội dung ghi chú').fill('Ghi chú này chỉ tồn tại trong phiên.')
  await page.getByRole('button', { name: 'Gửi ghi chú', exact: true }).click()
  await expect(page.getByLabel('Đã nhận lại ghi chú')).toHaveCount(1)
  await page.evaluate(() => (window as unknown as { testChatSocket: WebSocket }).testChatSocket.close())
  await expect(page.getByRole('alert')).toContainText('Bạn đã mất kết nối')
  await page.getByLabel('Tên đăng nhập', { exact: true }).fill('eve')
  await page.getByLabel('Mật khẩu', { exact: true }).fill('Chatapp123!')
  await page.getByRole('button', { name: 'Đăng nhập', exact: true }).click()
  await expect(page.getByRole('heading', { name: 'Ý tưởng hay, đừng để trôi.' })).toBeVisible()
  await expect(page.locator('.message-bubble')).toHaveCount(0)
  await page.getByRole('button', { name: 'Đăng xuất', exact: true }).click()
})

test('notes enforce UTF-8 byte limit and display HTML as text', async ({ page }) => {
  await login(page, 'frank')
  await page.getByLabel('Nội dung ghi chú').fill('é'.repeat(2049))
  await expect(page.getByRole('button', { name: 'Gửi ghi chú', exact: true })).toBeDisabled()
  await expect(page.getByText('Ghi chú vượt giới hạn 4096 byte.')).toBeVisible()
  const text = '<img src=x onerror=alert(1)> & Tiếng Việt 👋'
  await page.getByLabel('Nội dung ghi chú').fill(text)
  await page.getByRole('button', { name: 'Gửi ghi chú', exact: true }).click()
  await expect(page.locator('.message-bubble')).toHaveText(text)
  await expect(page.locator('.message-bubble img')).toHaveCount(0)
  await page.getByRole('button', { name: 'Đăng xuất', exact: true }).click()
})
