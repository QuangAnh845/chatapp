import { expect, test, type Page } from '@playwright/test'
import { befriend, findUser, login, logout } from './helpers'

async function ensureFriends(sender: Page, receiver: Page, username: string) {
  const dialog = await findUser(sender, username)
  await expect(dialog.getByRole('region', { name: 'Kết quả tìm bạn' })).toBeVisible()
  const already = await dialog.getByRole('button', { name: 'Nhắn tin', exact: true }).count()
  await dialog.getByRole('button', { name: 'Đóng tìm bạn', exact: true }).click()
  if (!already) await befriend(sender, receiver, username)
}
async function create(page: Page, name: string) {
  await page.getByRole('button', { name: 'Nhóm chat', exact: true }).click()
  await page.getByRole('button', { name: 'Tạo nhóm mới', exact: true }).click()
  const dialog = page.getByRole('dialog', { name: 'Tạo nhóm chat', exact: true })
  await dialog.getByLabel('Tên nhóm', { exact: true }).fill(name)
  await dialog.getByRole('button', { name: 'Tạo nhóm', exact: true }).click()
  await expect(dialog).toHaveCount(0)
  await expect(page.locator('.conversation-header h2')).toHaveText(name)
}
async function manage(page: Page, name: string) {
  await page.getByRole('button', { name: 'Thông tin nhóm', exact: true }).click()
  const dialog = page.getByRole('dialog', { name, exact: true })
  await expect(dialog.getByLabel('Thành viên nhóm', { exact: true })).toBeVisible()
  return dialog
}
async function invite(page: Page, group: string, username: string) {
  const dialog = await manage(page, group)
  const friend = dialog.getByLabel('Bạn bè có thể mời').locator('.friend-result').filter({ hasText: `@${username}` })
  await friend.getByRole('button', { name: 'Mời', exact: true }).click()
  await expect(friend).toContainText('Đã mời')
  await dialog.getByRole('button', { name: 'Đóng thông tin nhóm' }).click()
}
async function accept(page: Page, name: string) {
  const banner = page.getByRole('region', { name: 'Lời mời tham gia nhóm' })
  await expect(banner).toContainText(name)
  await banner.getByRole('button', { name: 'Tham gia nhóm', exact: true }).click()
  await expect(page.locator('.conversation-header h2')).toHaveText(name)
  await expect(banner).toHaveCount(0)
}
async function send(page: Page, text: string) {
  await page.getByLabel('Nội dung tin nhắn', { exact: true }).fill(text)
  await page.getByRole('button', { name: 'Gửi tin nhắn', exact: true }).click()
  await expect(page.locator('.message-bubble').filter({ hasText: text })).toBeVisible()
}

test('create a group, invite online and offline friends, and share saved history', async ({ browser }) => {
  const contexts = await Promise.all([browser.newContext(), browser.newContext(), browser.newContext()])
  try {
    const [alice, bob, charlie] = await Promise.all(contexts.map(context => context.newPage()))
    await login(alice, 'alice'); await login(bob, 'bob'); await login(charlie, 'charlie')
    await ensureFriends(alice, bob, 'bob'); await ensureFriends(alice, charlie, 'charlie')
    await logout(charlie)
    const name = 'Bài tập mạng 👋'
    await create(alice, name)
    await invite(alice, name, 'bob'); await invite(alice, name, 'charlie')
    await accept(bob, name)
    await send(bob, 'Bob: chào cả nhóm!')
    await expect(alice.locator('.message-bubble')).toHaveText(['Bob: chào cả nhóm!'])
    await expect(alice.locator('.message-sender')).toHaveText(['Bob'])
    await login(charlie, 'charlie'); await accept(charlie, name)
    await expect(charlie.locator('.message-bubble')).toHaveText(['Bob: chào cả nhóm!'])
    await send(charlie, 'Charlie đã tham gia ✨')
    const dialog = await manage(alice, name)
    await expect(dialog.getByLabel('Thành viên nhóm').locator('.friend-result')).toHaveCount(3)
    await alice.screenshot({ path: '../.tools/group-members-desktop.png' })
    await dialog.getByRole('button', { name: 'Đóng thông tin nhóm' }).click()
    await alice.screenshot({ path: '../.tools/group-chat-desktop.png' })
    await logout(bob); await login(bob, 'bob')
    await bob.getByRole('button', { name: `Nhóm ${name}`, exact: true }).click()
    await expect(bob.locator('.message-bubble')).toHaveText(['Bob: chào cả nhóm!', 'Charlie đã tham gia ✨'])
  } finally { for (const context of contexts) await context.close() }
})

test('offline unread messages, mixed conversation order, owner transfer and last member deletion', async ({ browser }) => {
  const owner = await browser.newContext(), member = await browser.newContext()
  try {
    const eve = await owner.newPage(), frank = await member.newPage()
    await login(eve, 'eve'); await login(frank, 'frank')
    await ensureFriends(eve, frank, 'frank')
    const name = 'Nhóm lưu tin offline'
    await create(eve, name); await invite(eve, name, 'frank'); await accept(frank, name)
    await logout(frank)
    await send(eve, 'Tin nhóm lúc Frank offline')
    await eve.getByRole('button', { name: 'Tin nhắn', exact: true }).click()
    const list = eve.getByRole('complementary', { name: 'Danh sách trò chuyện' })
    await eve.getByRole('button', { name: /^Frank / }).click()
    await send(eve, 'Tin riêng mới hơn nhóm')
    await expect(list.locator('.conversation-item').nth(1)).toContainText('Frank')
    await eve.getByRole('button', { name: `Nhóm ${name}`, exact: true }).click()
    await send(eve, 'Tin nhóm mới nhất')
    await expect(list.locator('.conversation-item').nth(1)).toContainText(name)
    await expect(eve.getByRole('button', { name: `Nhóm ${name}`, exact: true })).toContainText('Bạn: Tin nhóm mới nhất')
    await login(frank, 'frank')
    const row = frank.getByRole('button', { name: `Nhóm ${name}`, exact: true })
    await expect(row).toHaveAttribute('data-unread', 'true')
    await expect(row).toContainText('Eve: Tin nhóm mới nhất')
    await row.click(); await frank.bringToFront()
    await expect(frank.locator('.message-bubble')).toHaveText(['Tin nhóm lúc Frank offline', 'Tin nhóm mới nhất'])
    await expect(row).not.toHaveAttribute('data-unread', 'true')
    await logout(frank); await login(frank, 'frank')
    await expect(frank.getByRole('button', { name: `Nhóm ${name}`, exact: true })).not.toHaveAttribute('data-unread', 'true')
    const ownerDialog = await manage(eve, name)
    await ownerDialog.getByRole('button', { name: 'Rời nhóm', exact: true }).click()
    await expect(ownerDialog).toContainText('Quyền trưởng nhóm sẽ chuyển')
    await ownerDialog.getByRole('button', { name: 'Xác nhận rời nhóm', exact: true }).click()
    await expect(eve.getByRole('button', { name: `Nhóm ${name}`, exact: true })).toHaveCount(0)
    await frank.getByRole('button', { name: `Nhóm ${name}`, exact: true }).click()
    const memberDialog = await manage(frank, name)
    await expect(memberDialog.getByLabel('Thành viên nhóm')).toContainText('Frank (Bạn)@frankTrưởng nhóm')
    await memberDialog.getByRole('button', { name: 'Rời nhóm', exact: true }).click()
    await expect(memberDialog).toContainText('xóa nhóm và toàn bộ lịch sử')
    await memberDialog.getByRole('button', { name: 'Xác nhận rời nhóm', exact: true }).click()
    await expect(frank.getByRole('button', { name: `Nhóm ${name}`, exact: true })).toHaveCount(0)
  } finally { await owner.close(); await member.close() }
})

test('mobile group creation, separate drafts, message and leave confirmation', async ({ browser }) => {
  const context = await browser.newContext({ viewport: { width: 390, height: 844 }, isMobile: true, hasTouch: true })
  try {
    const page = await context.newPage(); await login(page, 'judy')
    await page.getByRole('button', { name: /Ghi chú của tôi/ }).click()
    await page.getByLabel('Nội dung ghi chú').fill('Ghi chú chưa gửi')
    await page.getByRole('button', { name: 'Quay lại danh sách' }).click()
    const name = 'Nhóm trên điện thoại'
    await create(page, name)
    await expect(page.getByLabel('Nội dung tin nhắn')).toHaveValue('')
    await send(page, 'Một tin nhắn từ điện thoại 📱')
    await page.screenshot({ path: '../.tools/group-chat-mobile.png' })
    expect(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth)).toBe(true)
    const dialog = await manage(page, name)
    await dialog.getByRole('button', { name: 'Rời nhóm', exact: true }).click()
    await dialog.getByRole('button', { name: 'Ở lại', exact: true }).click()
    await expect(dialog.getByRole('button', { name: 'Xác nhận rời nhóm', exact: true })).toHaveCount(0)
    await dialog.getByRole('button', { name: 'Đóng thông tin nhóm' }).click()
    await page.getByRole('button', { name: 'Quay lại danh sách' }).click()
    await page.getByRole('button', { name: 'Tin nhắn', exact: true }).click()
    await page.getByRole('button', { name: /Ghi chú của tôi/ }).click()
    await expect(page.getByLabel('Nội dung ghi chú')).toHaveValue('Ghi chú chưa gửi')
  } finally { await context.close() }
})
